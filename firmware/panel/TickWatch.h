// The guard on the chip's clocks (docs/systems/blackbox.md, "The clocks").
//
// The chip's system timer (SYSTIMER) has two counters, each 52 bits at 16 MHz. FreeRTOS takes its tick from one,
// a thousand a second on each core; esp_timer, and so millis(), takes its time from the other. On this chip either
// can lose part of its count by itself (ESP-IDF issue 18899: its low 26 bits go to zero, or the bits above them
// change). When the tick's does, its alarms wait for a time seconds away, every task that was waiting waits for
// good, and the interrupt watchdog, which the tick feeds, restarts the panel 300 ms later. When the other does,
// the panel's time runs backwards.
//
// So a third clock, a general-purpose timer (GPTimer) that is not part of that block, is compared with both
// counters a thousand times a second, and one that has jumped is given back what it lost (`guard`). Starting the
// tick's alarms again without that is worse than nothing: FreeRTOS's handler then counts the ticks since
// its last as four thousand million and works through them, which stopped the panel for 15 s on the bench. The same
// comes of a jump while that handler runs, so the panel has its own in its place, which does not believe such a
// count (`tickInterrupt`). And a time read inside a jump, before the guard has been, would have a task find its
// sensor silent for hours and start it again: every time on the chip is worked out by one small function of the
// vendor's, and the panel has its own in its place too, which goes by the third clock while the count is wrong
// (`systimer_ticks_to_us`).
//
// Behind it is a slower watch, for a tick stopped by anything else (`look`): every 10 ms, from esp_timer, at when
// each core last ticked. While they tick it keeps what the tick depends on, the registers as they are. When one
// has not for `stillMs` it writes down what has changed, puts back one thing at a time until the tick runs, and
// says which one did it.
//
// What both find is kept in RTC memory, so that a restart they could not prevent still has it.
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

// ---- The counters against a third clock ------------------------------------------------------------
constexpr int countsPerUs = 16;
constexpr uint32_t guardUs = 1000;
constexpr int64_t jumpCounts = 200 * countsPerUs;  // 0.2 ms: far over what reading the three apart takes.
constexpr int64_t alarmCounts = 2000 * countsPerUs;  // 2 ms: by less, the alarms come as late as that and no more.
// The three read together: esp_timer's counter, the tick's, and the GPTimer in microseconds.
struct Clocks {
  uint64_t unit[2], ref;
};
enum Jump : uint8_t { NoJump = 0, TimerJumped = 1, TickJumped = 2, BothJumped = 3, RefJumped = 4 };
// How far each counter is from where the reference says it should be, in counts: what it gained, or lost if negative.
inline int64_t strayed(const Clocks& was, const Clocks& now, int unit) {
  return int64_t(now.unit[unit] - was.unit[unit]) - int64_t(now.ref - was.ref) * countsPerUs;
}
// Which of the three jumped. Two that agree are believed: both apart from the reference by the same is the reference's.
inline uint8_t jumped(const Clocks& was, const Clocks& now) {
  int64_t a = strayed(was, now, 0), b = strayed(was, now, 1);
  bool timer = a > jumpCounts || a < -jumpCounts, tick = b > jumpCounts || b < -jumpCounts;
  if (timer && tick && a - b <= jumpCounts && b - a <= jumpCounts) return RefJumped;
  return uint8_t((timer ? TimerJumped : 0) | (tick ? TickJumped : 0));
}
// The ticks due on a core whose last was at `last`, from the tick's counter; -1 when the count cannot be right: behind
// the last, or a second and more past it, where the watchdog would long have restarted the panel.
constexpr uint32_t countsPerTick = 1000 * countsPerUs;
__attribute__((always_inline)) inline int32_t ticksDue(uint64_t last, uint64_t count) {
  int64_t d = int64_t(count - last);
  return d < 0 || d >= int64_t(1000) * countsPerTick ? -1 : int32_t(uint32_t(d) / countsPerTick);
}
// Whether a count of esp_timer's can be right, given one that was and is at most a moment old. What the chip loses or
// gains above its low 26 bits is 4.2 s and more; a count that lost those is behind.
__attribute__((always_inline)) inline bool believed(uint64_t good, uint64_t count) {
  int64_t d = int64_t(count - good);
  return d > -int64_t(countsPerTick) && d < int64_t(1500) * countsPerTick;
}
struct Repair {
  uint32_t atMs;  // By the count put back.
  uint8_t which;
  bool off;  // It had not jumped but been switched off, and was switched on again.
  int32_t ms[2];  // What each had gained, or lost if negative, to the nearest millisecond.
};
constexpr int keptRepairs = 8;
struct Repairs {
  uint32_t magic;
  uint32_t count, said;  // Since power-on, and of them logged.
  uint32_t odd;          // Readings apart once and right when read again: the count itself was whole.
  Repair repair[keptRepairs];
};
constexpr uint32_t repairsMagic = 0x4b434c43;  // "CLCK"
inline const char* jumpName(uint8_t which) {
  switch (which) {
    case TimerJumped: return "the time's counter";
    case TickJumped: return "the tick's counter";
    case BothJumped: return "both counters";
    case RefJumped: return "the third clock";
    default: return "none";
  }
}

// The attitude sensor's serial port, which shares two of those registers: its clocks and resets. In the same
// drives its interrupt met a port that was not there (a load fault at its receive buffer), and its stream
// once stopped until the port was opened again. On the bench the baud clock turned off does the first: the
// next access to that buffer, at the same address, is a fault and a crash. Ten milliseconds is usually sooner
// than the next access, and the panel's own writes look first (checkPort).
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
#include <driver/gptimer.h>
#include <hal/timer_ll.h>
#include <soc/hp_sys_clkrst_struct.h>
#include <soc/interrupt_core0_reg.h>
#include <soc/interrupt_core1_reg.h>
#include <soc/clic_reg.h>
#include <riscv/interrupt.h>
#include <esp_cpu.h>
#include "BlackboxNote.h"
extern "C" BaseType_t xPortSysTickHandler(void);
extern "C" void SysTickIsrHandler(void*);

namespace tickwatch {
RTC_NOINIT_ATTR Kept kept;
RTC_NOINIT_ATTR Repairs repairs;
gptimer_handle_t third;
volatile bool guarding = false;
bool tickTaken[2] = {};  // That core's tick goes through `tickInterrupt`.
volatile bool guardMay = false;
volatile uint32_t guardLooks = 0;
uint32_t guardWorst = 0;
uint64_t guardCycles = 0;
Clocks lastGood;  // The guard's own, and nobody else's once it runs.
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
__attribute__((always_inline)) inline uint64_t counterOf(int unit) {
  uint32_t low = counterLow(unit), high, again;
  for (;;) {  // As the vendor's own reading of it: an interrupt may take another snapshot between the halves.
    high = systimer_ll_get_counter_value_high(&SYSTIMER, unit);
    again = systimer_ll_get_counter_value_low(&SYSTIMER, unit);
    if (again == low) return uint64_t(high) << 32 | low;
    low = again;
  }
}
// The third clock, from its registers: the vendor's reading of it is in flash, and the time is asked for while the
// flash is being written too.
DRAM_ATTR timg_dev_t* thirdGroup = nullptr;
DRAM_ATTR uint32_t thirdTimer = 0;
__attribute__((always_inline)) inline uint64_t thirdUs() {
  timer_ll_trigger_soft_capture(thirdGroup, thirdTimer);
  return timer_ll_get_counter_value(thirdGroup, thirdTimer);
}
// Which of the chip's four it was given: the one that goes with the vendor's reading.
bool findThird() {
  for (int i = 0; i < 4; i++) {
    thirdGroup = TIMER_LL_GET_HW(i / 2);
    thirdTimer = i % 2;
    uint64_t before = 0, after = 0;
    gptimer_get_raw_count(third, &before);
    // One that is not running may never answer.
    auto& timer = thirdGroup->hw_timer[thirdTimer];
    timer.update.tx_update = 1;
    for (int tries = 0; timer.update.tx_update && tries < 100; tries++) esp_rom_delay_us(1);
    if (timer.update.tx_update) continue;
    uint64_t v = timer_ll_get_counter_value(thirdGroup, thirdTimer);
    gptimer_get_raw_count(third, &after);
    if (before && v >= before && v <= after) return true;
  }
  return false;
}
// The last reading found right, for `systimer_ticks_to_us`. Two of them, the guard writing the one not in use, so that
// nothing that reads waits for anything; `goodTurn` says which, and has moved on if one was written over meanwhile.
struct Good {
  uint64_t count, ref;
};
DRAM_ATTR volatile Good goods[2];
DRAM_ATTR volatile uint32_t goodTurn = 0;  // 0 until the guard runs.
DRAM_ATTR volatile uint32_t timesMended = 0;
void keepGood(const Clocks& c) {
  lastGood = c;
  volatile Good& g = goods[(goodTurn + 1) & 1];
  g.count = c.unit[0];
  g.ref = c.ref;
  __sync_synchronize();
  goodTurn = goodTurn + 1;
}
Clocks readClocks() {
  Clocks c;
  c.ref = thirdUs();
  for (int i = 0; i < 2; i++) c.unit[i] = counterOf(i);
  return c;
}
// FreeRTOS's tick, on each core: what its own handler does (port_systick.c), but for a count that cannot be right,
// which is left for the guard. One refused for a tenth of a second is right after all, and taken as it is.
DRAM_ATTR uint64_t lastTick[2];
DRAM_ATTR volatile uint32_t refused[2], refusedInAll = 0;
void IRAM_ATTR tickInterrupt(void*) {
  int core = xPortGetCoreID();
  SYSTIMER.int_clr.val = 1u << core;
  SYSTIMER.unit_op[1].timer_unit_update = 1;
  while (!SYSTIMER.unit_op[1].timer_unit_value_valid) {}
  uint32_t low = SYSTIMER.unit_val[1].lo.timer_unit_value_lo, high, again;
  for (;;) {
    high = SYSTIMER.unit_val[1].hi.timer_unit_value_hi;
    again = SYSTIMER.unit_val[1].lo.timer_unit_value_lo;
    if (again == low) break;
    low = again;
  }
  uint64_t count = uint64_t(high) << 32 | low;
  int32_t due = ticksDue(lastTick[core], count);
  if (due < 0) {
    refusedInAll = refusedInAll + 1;
    refused[core] = refused[core] + 1;
    if (refused[core] < 100) return;
    lastTick[core] = count - countsPerTick, due = 1;
  }
  refused[core] = 0;
  lastTick[core] += uint32_t(due) * countsPerTick;
  while (due-- > 0) xPortSysTickHandler();
}
// On the core it is for: in the place of FreeRTOS's own on the interrupt line that has it. A line of its own is not
// to be had, core 0's being all taken.
bool takeTick() {
  for (int line = 0; line < SOC_CPU_INTR_NUM; line++) {
    if (intr_handler_get(line) != SysTickIsrHandler) continue;
    portDISABLE_INTERRUPTS();
    lastTick[xPortGetCoreID()] = counterOf(1);
    intr_handler_set(line, tickInterrupt, nullptr);
    portENABLE_INTERRUPTS();
    return true;
  }
  return false;
}
void setCounter(int unit, uint64_t value) {
  systimer_ll_set_counter_value(&SYSTIMER, unit, value);
  systimer_ll_apply_counter_value(&SYSTIMER, unit);
}
// A thousand times a second, in the GPTimer's interrupt on core 0. A jump is put right here, before the next tick is
// due, and not handed to a task: with the tick's counter gone no task may ever run again.
bool guard(gptimer_handle_t, const gptimer_alarm_event_data_t*, void*) {
  if (!guardMay) return false;
  guardLooks = guardLooks + 1;
  uint32_t began = esp_cpu_get_cycle_count();
  struct Took {  // The longest it has held core 0, for the stress's report.
    uint32_t from;
    ~Took() {
      uint32_t n = esp_cpu_get_cycle_count() - from;
      if (n > guardWorst) guardWorst = n;
      guardCycles += n;
    }
  } took{began};
  Clocks now = readClocks();
  uint8_t which = jumped(lastGood, now);
  if (which == NoJump) {
    keepGood(now);
    return false;
  }
  // Read again before anything is touched: a single reading has been seen wrong with the count itself whole.
  now = readClocks();
  if (jumped(lastGood, now) != which) {
    repairs.odd = repairs.odd + 1;
    return false;  // The next look, from the same last good one, decides.
  }
  Repair r{};
  r.which = which;
  if (which == RefJumped) {
    r.ms[0] = r.ms[1] = int32_t(-strayed(lastGood, now, 0) / (1000 * countsPerUs));
    keepGood(now);
  } else {
    bool far[2] = {};
    for (int i = 0; i < 2; i++) {
      if (!(which >> i & 1)) continue;
      int64_t by = strayed(lastGood, now, i);
      r.ms[i] = int32_t(by / (1000 * countsPerUs));
      far[i] = by > alarmCounts || by < -alarmCounts;
      if (!(SYSTIMER.conf.val >> (30 - i) & 1)) {
        systimer_ll_enable_counter(&SYSTIMER, i, true);
        r.off = true;
      }
      setCounter(i, lastGood.unit[i] + (thirdUs() - lastGood.ref) * countsPerUs);
    }
    // Every alarm that goes by it is set off afresh from the count put back: the tick's two start their period
    // again and their handler makes up what was missed, and esp_timer's fires at once if its time has passed.
    // Only after a jump: a tick whose period is started again every millisecond never comes.
    if (far[1]) systimer_ll_apply_alarm_value(&SYSTIMER, 0), systimer_ll_apply_alarm_value(&SYSTIMER, 1);
    if (far[0]) systimer_ll_apply_alarm_value(&SYSTIMER, 2);
  }
  r.atMs = uint32_t(counterOf(0) / (1000 * countsPerUs));
  repairs.repair[repairs.count % keptRepairs] = r;
  repairs.count = repairs.count + 1;
  return false;
}
// On core 0, which is where its interrupt then stays: core 1 draws.
void startGuard(void* told) {
  gptimer_config_t config{};
  config.clk_src = GPTIMER_CLK_SRC_XTAL;  // The crystal the system timer goes by: the three never drift apart.
  config.direction = GPTIMER_COUNT_UP;
  config.resolution_hz = 1000000;
  gptimer_alarm_config_t alarm{};
  alarm.alarm_count = guardUs;
  gptimer_event_callbacks_t calls{};
  calls.on_alarm = [](gptimer_handle_t t, const gptimer_alarm_event_data_t* e, void* p) {
    // The count runs on and the alarm moves ahead of it, so that the count is a clock.
    gptimer_alarm_config_t next{};
    next.alarm_count = e->count_value + guardUs;
    gptimer_set_alarm_action(t, &next);
    return guard(t, e, p);
  };
  bool ok = gptimer_new_timer(&config, &third) == ESP_OK && gptimer_register_event_callbacks(third, &calls, nullptr) == ESP_OK &&
            gptimer_enable(third) == ESP_OK && gptimer_set_alarm_action(third, &alarm) == ESP_OK;
  ok = ok && gptimer_start(third) == ESP_OK;
  esp_rom_delay_us(50);
  if (ok && !(ok = findThird())) gptimer_stop(third);
  if (ok) {
    keepGood(readClocks());
    guardMay = true;
  }
  guarding = ok;
  tickTaken[0] = takeTick();
  xTaskNotifyGive(TaskHandle_t(told));
  vTaskDelete(nullptr);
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
  // The alarms again, only with the count known to be whole: behind where the tick left it, see the top.
  if (s.cure == None && guarding) {
    for (int i = 0; i < 2; i++) {
      systimer_ll_clear_alarm_int(&SYSTIMER, i);
      systimer_ll_apply_alarm_value(&SYSTIMER, i);
    }
    since = nowMs();
    if (ticking(since)) s.cure = Reload;
  }
  if (s.cure == None && guarding) {
    // The counter running from where it stands, and the alarms after it.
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
  if (s.cure == None) s.cure = Failed;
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
// From the guard's look and from the sensor's task before each byte it writes (imuPortCheck): one at a time.
portMUX_TYPE portLock = portMUX_INITIALIZER_UNLOCKED;
void lookAtPort(uint32_t now) {
  if (!imuPortOpen) {
    havePort = false;
    return;
  }
  portENTER_CRITICAL_SAFE(&portLock);
  Port p = readPort();
  if (!havePort) {
    portGood = p;
    havePort = true;
    portEXIT_CRITICAL_SAFE(&portLock);
    return;
  }
  uint32_t bits = 0;
  for (int i = 0; i < portParts; i++)
    if (p.part[i] != portGood.part[i]) bits |= 1u << i;
  if (!bits) {
    portEXIT_CRITICAL_SAFE(&portLock);
    return;
  }
  auto& c = HP_SYS_CLKRST;
  if (bits & 1) c.soc_clk_ctrl2.reg_uart1_apb_clk_en = portGood.part[0];
  if (bits & 2) c.soc_clk_ctrl1.reg_uart1_sys_clk_en = portGood.part[1];
  if (bits & 4) c.peri_clk_ctrl111.reg_uart1_clk_src_sel = portGood.part[2] >> 1, c.peri_clk_ctrl111.reg_uart1_clk_en = portGood.part[2] & 1;
  if (bits & 8) c.hp_rst_en1.reg_rst_en_uart1_core = portGood.part[3] >> 1, c.hp_rst_en1.reg_rst_en_uart1_apb = portGood.part[3] & 1;
  portWas = p;
  portChanged = bits;
  portAtMs = now;
  portChanges = portChanges + 1;
  portEXIT_CRITICAL_SAFE(&portLock);
}
// Before each byte written to the sensor: the look every 10 ms is usually sooner than the next access, but
// once, 8 s after a power-on, a write came first (CabinSensors.h, imuPortCheck).
void checkPort() {
  lookAtPort(nowMs());
}
// The guard goes by its own clock's alarm, which a jump of that clock would leave as far away as the tick's.
void keepGuard() {
  static uint32_t seen = 0;
  if (!guarding) return;
  if (guardLooks == seen) {
    gptimer_alarm_config_t next{};
    next.alarm_count = thirdUs() + guardUs;
    gptimer_set_alarm_action(third, &next);
  }
  seen = guardLooks;
}
void look(void*) {
  keepGuard();
  uint32_t now = nowMs();
  lookAtPort(now);
  if (!tickTimes[0] || !tickTimes[1]) return;
  // A tick inside a jump wrote down its time by the count that had jumped: the next look has a right one.
  static uint32_t repairsSeen = 0;
  if (repairsSeen != repairs.count) {
    repairsSeen = repairs.count;
    return;
  }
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
  if (xTaskCreatePinnedToCore(startGuard, "clock_guard", 4096, xTaskGetCurrentTaskHandle(), 5, nullptr, 0) == pdPASS)
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
  tickTaken[1] = takeTick();  // This core's: setup runs on core 1.
  if (!guarding) logNote("PANEL CLOCK guard did not start: a jump of the chip's counters will restart the panel");
  if (!tickTaken[0] || !tickTaken[1]) logNote("PANEL CLOCK the tick's own handler stayed on core %s: a jump while it runs will restart the panel", tickTaken[1] ? "0" : tickTaken[0] ? "1" : "0 and 1");
  imuPortCheck = checkPort;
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
void sayRepairs(bool before) {
  if (repairs.count - repairs.said > uint32_t(keptRepairs)) repairs.said = repairs.count - keptRepairs;
  while (repairs.said != repairs.count) {
    Repair r = repairs.repair[repairs.said % keptRepairs];
    repairs.said = repairs.said + 1;
    logNote("PANEL CLOCK %s %s%s at %lu ms: time %+ld ms, tick %+ld ms; put back (%lu since power-on)", jumpName(r.which), r.off ? "stopped" : "jumped",
            before ? " in the session before" : "", (unsigned long)r.atMs, (long)r.ms[0], (long)r.ms[1], (unsigned long)repairs.said);
  }
}
// What a session that ended had not said yet. In setup, once the blackbox is up.
void sayBefore(bool poweredOn) {
  if (repairs.magic != repairsMagic || poweredOn) {
    repairs = Repairs{};
    repairs.magic = repairsMagic;
  }
  sayRepairs(true);
  if (kept.magic == keptMagic && !poweredOn) {
    uint32_t from = kept.stops > kept.said + keptStops ? kept.stops - keptStops : kept.said;
    for (uint32_t i = from; i < kept.stops; i++) say(kept.stop[i % keptStops], true);
  }
  kept = Kept{};
  kept.magic = keptMagic;
}
// On the bench: one half of a counter's bits gone, as the chip does it. The tick's loses its low 26; esp_timer's, those
// above; `other` the other way about.
int stressLeft = 0, stressStep = 0;
uint32_t stressFrom = 0;
void jump(int unit, bool other) {
  constexpr uint64_t low = (1ull << 26) - 1;
  uint64_t was = counterOf(unit);
  setCounter(unit, (unit == 1) != other ? was & ~low : was & low);
}
void serviceStress() {
  if (!stressLeft) return;
  if (stressStep++ % 2) return;  // A pass between each.
  int k = stressLeft % 5;
  if (k == 4) jump(0, false), jump(1, false);
  else jump(k & 1, k & 2);
  if (--stressLeft) return;
  delay(5);
  Clocks c = readClocks();
  Serial.printf("PANEL CLOCK stress done: %lu put back, %lu odd readings; the tick %ld us behind the time, %ld ticks off; "
                "%lu ticks refused, %lu times mended; the guard takes %lu cycles, %lu at most\n",
                (unsigned long)(repairs.count - stressFrom), (unsigned long)repairs.odd,
                (long)((int64_t(c.unit[0]) - int64_t(c.unit[1])) / countsPerUs), (long)(int32_t(millis()) - int32_t(xTaskGetTickCount())), (unsigned long)refusedInAll, (unsigned long)timesMended,
                (unsigned long)(guardCycles / (guardLooks ? guardLooks : 1)), (unsigned long)guardWorst);
}
// Once a pass of the loop.
void service() {
  serviceStress();
  sayRepairs(false);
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
    // The port's bus, register and baud clocks off, and a byte written to the sensor at once, before the 10
    // ms look: the write looks first and puts them back. On this panel a write with them off, or with the
    // port held in reset, did not fault even without the look, so this shows the look working, not the road's
    // crash prevented.
    case 'o':
      HP_SYS_CLKRST.soc_clk_ctrl2.reg_uart1_apb_clk_en = 0;
      HP_SYS_CLKRST.soc_clk_ctrl1.reg_uart1_sys_clk_en = 0;
      HP_SYS_CLKRST.peri_clk_ctrl111.reg_uart1_clk_en = 0;
      imuWriteFlag(true);
      break;
    case 'd':  // Both of that port's pins let go: the sensor is neither heard nor told until its task opens the port again.
      esp_rom_gpio_connect_in_signal(GPIO_MATRIX_CONST_ONE_INPUT, UART1_RXD_PAD_IN_IDX, false);
      esp_rom_gpio_connect_out_signal(47, SIG_GPIO_OUT_IDX, false, false);
      break;
    case 'u':  // The GPS port's speed set again and again beside the sensor's stream, as a quiet receiver has it.
      for (int i = 0; i < 4000; i++) uart_set_baudrate(UART_NUM_2, i & 1 ? 115200 : 38400);
      Serial.println("PANEL TICK GPS port speed set 4000 times");
      break;
    // The fault itself, as the chip makes it: the tick's counter, esp_timer's, and the third clock, which is not to
    // be believed against the two. And 500 of them, one after another.
    case 'b': jump(1, false); break;
    case 'k': jump(0, false); break;
    case 'g': gptimer_set_raw_count(third, 0); break;
    case 'n':
      Serial.printf("PANEL CLOCK stress: the tick now %ld ticks off\n", (long)(int32_t(millis()) - int32_t(xTaskGetTickCount())));
      stressLeft = 500, stressFrom = repairs.count;
      break;
    case 'p': spoilCabinBarometer(); break;
    // And the restarts themselves, for what the next start makes of them: the interrupt watchdog's, and a crash's.
    case 'w':
      portDISABLE_INTERRUPTS();
      for (;;) {}
    case 'x': *reinterpret_cast<volatile uint32_t*>(4) = 0; break;
    default: break;
  }
}
}  // namespace tickwatch

// The vendor's two, from esp_hw_support's systimer.c, which holds nothing else: with these here the linker does not take
// that file. All the chip's time goes through the first: esp_timer_get_time() is it and a reading of the counter, and
// millis(), micros() and the vendor's own timeouts are that.
extern "C" uint64_t IRAM_ATTR systimer_ticks_to_us(uint64_t ticks) {
  using namespace tickwatch;
  for (uint32_t turn = goodTurn; turn; turn = goodTurn) {
    uint64_t count = goods[turn & 1].count, ref = goods[turn & 1].ref;
    __sync_synchronize();
    if (goodTurn != turn) continue;  // Written over meanwhile, perhaps.
    if (believed(count, ticks)) break;
    timesMended = timesMended + 1;
    return (count + (thirdUs() - ref) * countsPerUs) / countsPerUs;
  }
  return ticks / countsPerUs;
}
extern "C" uint64_t IRAM_ATTR systimer_us_to_ticks(uint64_t us) { return us * tickwatch::countsPerUs; }
#endif
