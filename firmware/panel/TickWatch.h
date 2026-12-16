// The watch on the operating system's tick (docs/systems/blackbox.md, "The tick").
//
// FreeRTOS counts time with a tick interrupt on each core, a thousand a second, both from one counter of the
// chip's system timer (SYSTIMER). In a drive of December 2026 that tick stopped on both cores in the same
// millisecond, four times: every task that was waiting waited for good, and the interrupt watchdog, which the
// tick feeds, restarted the panel 300 ms later. The chip's other timer (esp_timer, the same block's other
// counter) ran on through each of them, so this watch runs from that: every 10 ms it looks at when each core last
// ticked. While they tick it keeps what the tick depends on, the registers as they are. When one has not for
// `stillMs` it writes down what has changed, puts back one thing at a time until the tick runs, and says which
// one did it.
//
// What it finds is kept in RTC memory, so that a restart it could not prevent still has it.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace tickwatch {
// What the tick depends on, each a register and the bits of it that matter. In the order they are put back.
enum Part : uint8_t {
  BusClock,       // The system timer's clock gate, in a register shared with the serial ports' and others'.
  Reset,          // Its reset line, shared likewise.
  Config,         // The counters and alarms running, and what may stall them.
  Alarm0, Alarm1, // Each core's alarm: which counter, its period.
  Enable,         // The alarms' interrupts let out.
  Route0, Route1, // Each core's alarm to its interrupt line.
  Line0, Line1,   // That line in each core's interrupt controller.
  PartCount
};
inline const char* partName(int p) {
  static const char* const names[PartCount] = {"bus clock", "reset", "config", "alarm 0", "alarm 1", "interrupt enable",
                                               "route 0", "route 1", "line 0", "line 1"};
  return p >= 0 && p < PartCount ? names[p] : "none";
}
// What was done last when the tick came back, after the parts.
enum Cure : uint8_t { None = PartCount, Waited, Reload, Counter, Failed };
inline const char* cureName(int c) {
  switch (c) {
    case None: return "not tried";
    case Waited: return "nothing: it came back";
    case Reload: return "the alarms loaded again";
    case Counter: return "the counter loaded again";
    case Failed: return "nothing brought it back";
    default: return partName(c);
  }
}
struct Registers {
  uint32_t part[PartCount];
};
// The parts that are not as they were, a bit each.
inline uint16_t changed(const Registers& good, const Registers& now) {
  uint16_t bits = 0;
  for (int i = 0; i < PartCount; i++)
    if (good.part[i] != now.part[i]) bits |= uint16_t(1u << i);
  return bits;
}
constexpr uint32_t lookUs = 10000, stillMs = 15;
// A core has not ticked for `stillMs`. Both times are esp_timer's, in milliseconds, and one core's can be
// written after `now` was read.
inline bool still(uint32_t now, uint32_t tickMs) {
  return tickMs && int32_t(now - tickMs) >= int32_t(stillMs);
}

// Both cores have ticked since a time, and not only in that same millisecond.
inline bool ticked(uint32_t tick0, uint32_t tick1, uint32_t since) {
  return int32_t(tick0 - since) > 1 && int32_t(tick1 - since) > 1;
}

// The attitude sensor's serial port, which shares two of those registers: its clocks and resets. In the same drives
// its interrupt met a port that was not there (a load fault at its receive buffer), and its stream once stopped
// until the port was opened again. On the bench the baud clock turned off does the first: the next access to that
// buffer, at the same address, is a fault and a crash. Ten milliseconds is usually sooner than the next access.
constexpr int portParts = 4;
inline const char* portPartName(int p) {
  static const char* const names[portParts] = {"bus clock", "register clock", "baud clock", "reset"};
  return names[p];
}
struct Port {
  uint32_t part[portParts];
};

// One stop, as it is kept.
struct Stop {
  uint32_t atMs, stillForMs[2], lostMs;
  uint32_t counter[2], counterLater[2];  // Both counters' low words, and again 100 us later: running or not.
  uint32_t raw, status;                  // The interrupts pending and let out.
  uint16_t changed;
  uint8_t cure;
  Registers good, now;
};
constexpr int keptStops = 4;
struct Kept {
  uint32_t magic;
  uint32_t stops;  // Since power-on.
  uint32_t said;   // Of them, how many have been logged.
  Stop stop[keptStops];
};
constexpr uint32_t keptMagic = 0x4b434954;  // "TICK"
}  // namespace tickwatch

#if defined(ARDUINO_ARCH_ESP32)
#include <esp_timer.h>
#include <esp_rom_sys.h>
#include <esp_rom_gpio.h>
#include <soc/gpio_sig_map.h>
#include <soc/gpio_pins.h>
#include <hal/systimer_ll.h>
#include <driver/uart.h>
#include <soc/hp_sys_clkrst_struct.h>
#include <soc/interrupt_core0_reg.h>
#include <soc/interrupt_core1_reg.h>
#include <soc/clic_reg.h>
#include "BlackboxNote.h"

namespace tickwatch {
RTC_NOINIT_ATTR Kept kept;
// As they were the last time both cores ticked after they were read: what is read in the moment between the
// tick stopping and its being missed is already wrong. `maybe` waits for those ticks.
Registers good, maybe;
uint32_t maybeAt = 0;
bool haveGood = false;
esp_timer_handle_t timer;

// The controller's own registers are each core's; the other core's are seen from either at an offset.
volatile uint32_t* lineRegister(int core, uint32_t line) {
  uint32_t offset = core == xPortGetCoreID() ? 0 : DUALCORE_CLIC_CTRL_OFF;
  return reinterpret_cast<volatile uint32_t*>(CLIC_INT_CTRL_REG(line & 0x3f) + offset);
}
volatile uint32_t* routeRegister(int core) {
  return reinterpret_cast<volatile uint32_t*>(core ? INTERRUPT_CORE1_SYSTIMER_TARGET1_INT_MAP_REG
                                                  : INTERRUPT_CORE0_SYSTIMER_TARGET0_INT_MAP_REG);
}
Registers readRegisters() {
  Registers r;
  r.part[BusClock] = HP_SYS_CLKRST.soc_clk_ctrl2.reg_systimer_apb_clk_en;
  r.part[Reset] = HP_SYS_CLKRST.hp_rst_en1.reg_rst_en_stimer;
  r.part[Config] = SYSTIMER.conf.val;
  r.part[Alarm0] = SYSTIMER.target_conf[0].val;
  r.part[Alarm1] = SYSTIMER.target_conf[1].val;
  r.part[Enable] = SYSTIMER.int_ena.val;
  for (int core = 0; core < 2; core++) {
    r.part[Route0 + core] = *routeRegister(core);
    // Bit 0 is the interrupt pending: it comes and goes.
    r.part[Line0 + core] = *lineRegister(core, r.part[Route0 + core]) & ~1u;
  }
  return r;
}
void putBack(int part, uint32_t value) {
  switch (part) {
    case BusClock: HP_SYS_CLKRST.soc_clk_ctrl2.reg_systimer_apb_clk_en = value; break;
    case Reset: HP_SYS_CLKRST.hp_rst_en1.reg_rst_en_stimer = value; break;
    case Config: SYSTIMER.conf.val = value; break;
    case Alarm0:
    case Alarm1:
      SYSTIMER.target_conf[part - Alarm0].val = value;
      systimer_ll_apply_alarm_value(&SYSTIMER, part - Alarm0);
      break;
    case Enable: SYSTIMER.int_ena.val = value; break;
    case Route0:
    case Route1: *routeRegister(part - Route0) = value; break;
    case Line0:
    case Line1: *lineRegister(part - Line0, good.part[Route0 + part - Line0]) = value; break;
  }
}
uint32_t counterLow(int unit) {
  systimer_ll_counter_snapshot(&SYSTIMER, unit);
  for (int i = 0; i < 100 && !systimer_ll_is_counter_value_valid(&SYSTIMER, unit); i++) esp_rom_delay_us(1);
  return systimer_ll_get_counter_value_low(&SYSTIMER, unit);
}
uint32_t nowMs() { return uint32_t(esp_timer_get_time() / 1000); }

volatile bool busy = false;  // A stop is being worked on: not to be told of yet.
volatile uint32_t* tickTimes = nullptr;  // Each core's last tick (LoopWhere::tickMs).
// Both cores have ticked since `since`, within 3 ms.
bool ticking(uint32_t since) {
  for (int i = 0; i < 30; i++) {
    if (int32_t(tickTimes[0] - since) > 0 && int32_t(tickTimes[1] - since) > 0) return true;
    esp_rom_delay_us(100);
  }
  return false;
}
void recover(uint32_t now) {
  Stop s{};
  s.atMs = now;
  for (int i = 0; i < 2; i++) s.stillForMs[i] = now - tickTimes[i];
  s.good = good;
  s.now = readRegisters();
  s.changed = changed(s.good, s.now);
  s.raw = SYSTIMER.int_raw.val;
  s.status = SYSTIMER.int_st.val;
  for (int i = 0; i < 2; i++) s.counter[i] = counterLow(i);
  esp_rom_delay_us(100);
  for (int i = 0; i < 2; i++) s.counterLater[i] = counterLow(i);
  s.cure = None;
  // Kept before anything is tried, in case trying ends it. One that was not brought back is tried again
  // every look until the watchdog's time is up, and stays the one stop it is: the first account is the one
  // that says what changed.
  static bool again = false;
  Stop spare;
  Stop& k = again ? spare : kept.stop[kept.stops % keptStops];
  k = s;
  if (!again) kept.stops++;
  uint32_t since = nowMs();
  if (ticking(since)) s.cure = Waited;
  for (int p = 0; p < PartCount && s.cure == None; p++) {
    if (!(s.changed >> p & 1)) continue;
    putBack(p, good.part[p]);
    since = nowMs();
    if (ticking(since)) s.cure = p;
  }
  if (s.cure == None) {
    for (int i = 0; i < 2; i++) {
      systimer_ll_clear_alarm_int(&SYSTIMER, i);
      systimer_ll_apply_alarm_value(&SYSTIMER, i);
    }
    since = nowMs();
    if (ticking(since)) s.cure = Reload;
  }
  if (s.cure == None) {
    // The counter from where it stands, and the alarms after it.
    systimer_ll_enable_counter(&SYSTIMER, 1, true);
    for (int i = 0; i < 2; i++) {
      systimer_ll_enable_alarm(&SYSTIMER, i, false);
      systimer_ll_enable_alarm_oneshot(&SYSTIMER, i);
      systimer_ll_enable_alarm_period(&SYSTIMER, i);
      systimer_ll_apply_alarm_value(&SYSTIMER, i);
      systimer_ll_enable_alarm(&SYSTIMER, i, true);
      systimer_ll_enable_alarm_int(&SYSTIMER, i, true);
    }
    since = nowMs();
    s.cure = ticking(since) ? Counter : Failed;
  }
  s.lostMs = nowMs() - now + (s.stillForMs[0] > s.stillForMs[1] ? s.stillForMs[0] : s.stillForMs[1]);
  k = s;
  again = s.cure == Failed;
}
Port readPort() {
  auto& c = HP_SYS_CLKRST;
  return Port{{c.soc_clk_ctrl2.reg_uart1_apb_clk_en, c.soc_clk_ctrl1.reg_uart1_sys_clk_en,
               uint32_t(c.peri_clk_ctrl111.reg_uart1_clk_src_sel << 1 | c.peri_clk_ctrl111.reg_uart1_clk_en),
               uint32_t(c.hp_rst_en1.reg_rst_en_uart1_core << 1 | c.hp_rst_en1.reg_rst_en_uart1_apb)}};
}
Port portGood, portWas;
volatile uint32_t portSaid = 0, portChanges = 0, portChanged = 0, portAtMs = 0;
bool havePort = false;
void lookAtPort(uint32_t now) {
  if (!imuPortOpen) {
    havePort = false;
    return;
  }
  Port p = readPort();
  if (!havePort) {
    portGood = p;
    havePort = true;
    return;
  }
  uint32_t bits = 0;
  for (int i = 0; i < portParts; i++)
    if (p.part[i] != portGood.part[i]) bits |= 1u << i;
  if (!bits) return;
  auto& c = HP_SYS_CLKRST;
  if (bits & 1) c.soc_clk_ctrl2.reg_uart1_apb_clk_en = portGood.part[0];
  if (bits & 2) c.soc_clk_ctrl1.reg_uart1_sys_clk_en = portGood.part[1];
  if (bits & 4) c.peri_clk_ctrl111.reg_uart1_clk_src_sel = portGood.part[2] >> 1, c.peri_clk_ctrl111.reg_uart1_clk_en = portGood.part[2] & 1;
  if (bits & 8) c.hp_rst_en1.reg_rst_en_uart1_core = portGood.part[3] >> 1, c.hp_rst_en1.reg_rst_en_uart1_apb = portGood.part[3] & 1;
  portWas = p;
  portChanged = bits;
  portAtMs = now;
  portChanges = portChanges + 1;
}
void look(void*) {
  uint32_t now = nowMs();
  lookAtPort(now);
  if (!tickTimes[0] || !tickTimes[1]) return;
  if (!still(now, tickTimes[0]) && !still(now, tickTimes[1])) {
    if (!maybeAt || ticked(tickTimes[0], tickTimes[1], maybeAt)) {
      if (maybeAt) good = maybe, haveGood = true;
      maybe = readRegisters();
      maybeAt = now;
    }
    return;
  }
  if (!haveGood) return;
  busy = true;
  recover(now);
  busy = false;
}
// `times`: where each core's tick hook writes when it ran. After the hooks are in.
void begin(volatile uint32_t* times) {
  tickTimes = times;
  const esp_timer_create_args_t args = {look, nullptr, ESP_TIMER_TASK, "tick_watch", true};
  if (esp_timer_create(&args, &timer) == ESP_OK) esp_timer_start_periodic(timer, lookUs);
}
void say(const Stop& s, bool before) {
  char what[160] = "nothing";
  int used = 0;
  for (int p = 0; p < PartCount; p++)
    if (s.changed >> p & 1 && used < int(sizeof(what)) - 40)
      used += snprintf(what + used, sizeof(what) - used, "%s%s %08lx for %08lx", used ? ", " : "", partName(p),
                       (unsigned long)s.now.part[p], (unsigned long)s.good.part[p]);
  logNote("PANEL TICK stopped%s at %lu ms: core 0 still for %lu ms, core 1 %lu; changed: %s", before ? " in the session before" : "",
          (unsigned long)s.atMs, (unsigned long)s.stillForMs[0], (unsigned long)s.stillForMs[1], what);
  logNote("PANEL TICK counters moved %ld and %ld in 100 us, pending %lx let out %lx; brought back by %s, %lu ms lost",
          (long)int32_t(s.counterLater[0] - s.counter[0]), (long)int32_t(s.counterLater[1] - s.counter[1]), (unsigned long)s.raw,
          (unsigned long)s.status, cureName(s.cure), (unsigned long)s.lostMs);
}
// What a session that ended had not said yet. In setup, once the blackbox is up.
void sayBefore(bool poweredOn) {
  if (kept.magic == keptMagic && !poweredOn) {
    uint32_t from = kept.stops > kept.said + keptStops ? kept.stops - keptStops : kept.said;
    for (uint32_t i = from; i < kept.stops; i++) say(kept.stop[i % keptStops], true);
  }
  kept = Kept{};
  kept.magic = keptMagic;
}
// Once a pass of the loop.
void service() {
  if (portSaid != portChanges) {
    portSaid = portChanges;
    char what[120];
    int used = 0;
    for (int i = 0; i < portParts; i++)
      if (portChanged >> i & 1)
        used += snprintf(what + used, sizeof(what) - used, "%s%s %lx for %lx", used ? ", " : "", portPartName(i),
                         (unsigned long)portWas.part[i], (unsigned long)portGood.part[i]);
    logNote("PANEL IMU port changed at %lu ms and put back (%lu times): %s", (unsigned long)portAtMs, (unsigned long)portSaid, what);
  }
  while (!busy && kept.said < kept.stops) {
    if (kept.stops - kept.said > keptStops) kept.said = kept.stops - keptStops;
    Stop s = kept.stop[kept.said % keptStops];
    kept.said++;
    say(s, false);
  }
}
// On the bench (USB 'jbench' and a letter): the tick stopped on purpose, to see the watch bring it back.
void breakTick(char how) {
  Serial.printf("PANEL TICK stopped on purpose (%c)\n", how);
  Serial.flush();
  switch (how) {
    case 'c': systimer_ll_enable_counter(&SYSTIMER, 1, false); break;
    case 'a': systimer_ll_enable_alarm(&SYSTIMER, 0, false), systimer_ll_enable_alarm(&SYSTIMER, 1, false); break;
    case 'i': systimer_ll_enable_alarm_int(&SYSTIMER, 0, false), systimer_ll_enable_alarm_int(&SYSTIMER, 1, false); break;
    case 'r': *routeRegister(1) = 0; break;
    case 's': HP_SYS_CLKRST.soc_clk_ctrl1.reg_uart1_sys_clk_en = 0; break;  // The sensor's port, its register clock.
    case 'q': HP_SYS_CLKRST.peri_clk_ctrl111.reg_uart1_clk_en = 0; break;   // And its baud clock.
    case 'd':  // Both of that port's pins let go: the sensor is neither heard nor told until its task opens the port again.
      esp_rom_gpio_connect_in_signal(GPIO_MATRIX_CONST_ONE_INPUT, UART1_RXD_PAD_IN_IDX, false);
      esp_rom_gpio_connect_out_signal(47, SIG_GPIO_OUT_IDX, false, false);
      break;
    case 'u':  // The GPS port's speed set again and again beside the sensor's stream, as a quiet receiver has it.
      for (int i = 0; i < 4000; i++) uart_set_baudrate(UART_NUM_2, i & 1 ? 115200 : 38400);
      Serial.println("PANEL TICK GPS port speed set 4000 times");
      break;
    // And the restarts themselves, for what the next start makes of them: the interrupt watchdog's, and a crash's.
    case 'w':
      portDISABLE_INTERRUPTS();
      for (;;) {}
    case 'x': *reinterpret_cast<volatile uint32_t*>(4) = 0; break;
    default: break;
  }
}
}  // namespace tickwatch
#endif
