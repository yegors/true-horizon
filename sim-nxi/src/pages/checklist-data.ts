// The DA40 NG electronic checklists, written for this simulator in our own short wording from the
// procedures of the airplane flight manual (chapters 3, 4A and 4B). For practice in the simulator
// only: the approved flight manual governs the real airplane.
//
// An item is "challenge|response"; an item that starts with "> " is a note (not checkable), and
// "# " starts a condition line ("If ...").

export interface ChecklistDef {
  name: string;
  items: string[];
}
export interface ChecklistGroup {
  name: string;
  emergency?: boolean;
  lists: ChecklistDef[];
}

export const CHECKLISTS: ChecklistGroup[] = [
  {
    name: "Normal Procedures",
    lists: [
      {
        name: "Before Engine Start",
        items: [
          "Pre-flight inspection|DONE",
          "Baggage, tow bar|STOWED",
          "Fuel selector|NORMAL, guarded",
          "Power lever|IDLE",
          "Parking brake|SET",
          "Alternate air|CLOSED",
          "Alternate static|CLOSED",
          "Engine master|OFF",
          "ECU voter|AUTO",
          "Fuel pumps|OFF",
          "Lights|ALL OFF",
          "Emergency switch|OFF, guarded",
          "ELT|ARMED",
          "Circuit breakers|ALL IN",
          "Flaps|UP",
          "Pitot heat|OFF",
          "Fuel transfer|OFF",
          "> With ground power: connect it now",
          "Propeller area|CLEAR",
          "Electric master|ON, avionics fan heard",
          "Pedals, seats|ADJUSTED",
          "Passenger briefing|GIVEN",
          "Harnesses|FASTENED",
          "Rear door|CLOSED, LATCHED",
          "Canopy|POSITION 1 or 2",
          "G1000|ON, power-up page ACKNOWLEDGED",
          "MFD|ENGINE page",
          "Fuel quantity|CHECKED, set if needed",
          "Fuel temperature|CHECKED",
          "Anti-collision light|ON",
        ],
      },
      {
        name: "Engine Start",
        items: [
          "Propeller area|CLEAR",
          "Engine master|ON",
          "Annunciations, gauges|CHECKED",
          "Glow lamp|OUT",
          "Key|START",
          "Oil pressure|OUT OF RED within 3 s",
          "Volts, amps|CHECKED",
          "Annunciations, gauges|CHECKED",
        ],
      },
      {
        name: "After Engine Start",
        items: [
          "> Ground power used: disconnect it",
          "Oil pressure|CHECKED",
          "Idle RPM|710 ±30",
          "Circuit breakers|ALL IN",
          "Pitot heat|ON, caution and amps checked",
          "Pitot heat|OFF",
          "Avionics master|ON",
          "FMS (profile, flight plan, radios, speeds)|SET UP",
          "Autopilot pre-flight test|DONE",
          "Flood light|AS NEEDED",
          "Position lights|AS NEEDED",
          "Flaps|FULL TRAVEL, then T/O",
          "Altimeters (2)|SET",
          "Standby attitude|CHECKED",
          "Transponder|CODE, MODE SET",
          "Engine temperatures|CHECKED",
          "> Warm up at no more than 50% load",
        ],
      },
      {
        name: "Taxiing",
        items: ["Parking brake|RELEASED", "Brakes|TESTED", "Flight instruments, compass|CHECKED, moving correctly"],
      },
      {
        name: "Before Take-Off",
        items: [
          "Parking brake|SET",
          "Harnesses|FASTENED",
          "Backrests|UPRIGHT",
          "Rear door|CLOSED, LATCHED",
          "Canopy|CLOSED, LATCHED",
          "Door caution|OUT",
          "Circuit breakers|ALL IN",
          "Elevator trim|CHECKED, T/O",
          "Flaps|T/O",
          "Flight controls|FREE, CORRECT",
          "Power lever|IDLE",
          "MFD|ENGINE page",
          "Engine gauges|IN THE GREEN",
          "> Gearbox at least 38 °C recommended before the ECU test",
          "ECU voter|A, AUTO, B, AUTO",
          "ECU test (hold button: ECU A/B FAIL on, prop cycles, lights out)|DONE",
          "Pitot heat|AS NEEDED",
          "Transponder|CODE, MODE SET",
          "Fuel pumps|ON",
          "MFD|DEFAULT pages",
          "Parking brake|RELEASED",
        ],
      },
      {
        name: "Line Up",
        items: ["Landing light|ON", "Final approach|CLEAR", "Runway|CONFIRMED", "Available power (10 s MAX, 2200-2300 RPM)|CHECKED"],
      },
      {
        name: "Take-Off",
        items: ["Power lever|MAX", "Rotate|56-67 KIAS by mass", "Climb speed (flaps T/O)|72 KIAS", "> At a safe height: flaps UP, climb power"],
      },
      {
        name: "Climb",
        items: ["Flaps|UP", "Fuel pumps|OFF", "Climb power|SET", "Cruise climb (flaps UP)|88 KIAS", "Landing light|OFF"],
      },
      {
        name: "Cruise",
        items: ["Power|SET", "Engine gauges|IN THE GREEN", "Fuel transfer|AS NEEDED", "> Keep the auxiliary-to-main imbalance within limits"],
      },
      {
        name: "Descent / Approach",
        items: [
          "Weather, landing data|OBTAINED",
          "Altimeters (2)|SET",
          "COM, NAV, FMS|SET",
          "Harnesses|FASTENED",
          "Backrests|UPRIGHT",
          "Fuel transfer|AS NEEDED",
          "Parking brake|OFF (checked)",
          "Fuel pumps|ON",
          "Landing light|ON",
        ],
      },
      {
        name: "Before Landing",
        items: ["> Downwind, or base at the latest", "Flaps|T/O", "> On final", "Flaps|LDG", "Approach speed (flaps LDG)|66-77 KIAS by mass"],
      },
      {
        name: "Go-Around",
        items: ["Power lever|MAX", "Flaps|T/O", "Climb speed|72 KIAS", "> At a safe height: flaps UP"],
      },
      {
        name: "After Landing",
        items: ["Flaps|UP", "Pitot heat|OFF", "Fuel pumps|OFF", "Alternate air|CLOSED", "Landing, taxi lights|AS NEEDED", "Transponder|AS NEEDED"],
      },
      {
        name: "Shutdown",
        items: [
          "Parking brake|SET",
          "Power lever|IDLE (≤10% load) for 1 min",
          "ELT|NOT TRANSMITTING",
          "Engine page|CHECKED",
          "Time in service|NOTED",
          "Avionics master|OFF",
          "Electrical equipment except ACL|OFF",
          "Engine master|OFF",
          "Anti-collision light|OFF",
          "> When the engine gauges show X",
          "Electric master|OFF",
          "Key|REMOVED",
        ],
      },
      {
        name: "Securing",
        items: ["Parking brake|RELEASED, chocks in", "Pitot cover|ON", "Tie-downs|SECURED"],
      },
    ],
  },
  {
    name: "Emergency Procedures",
    emergency: true,
    lists: [
      {
        name: "Engine Failure In Flight",
        items: ["Airspeed|88 KIAS", "Flaps|UP", "> Height permitting: Windmill Restart; otherwise Emergency Landing"],
      },
      {
        name: "Windmill Restart",
        items: [
          "> Restart altitude: up to 16,400 ft PA at once, 10,000 ft PA within 2 min",
          "Airspeed|88 KIAS",
          "Power lever|IDLE",
          "ECU voter|AUTO (checked)",
          "Fuel selector|NORMAL (checked)",
          "Alternate air|AS NEEDED",
          "Fuel quantity|CHECKED",
          "Fuel transfer|AS NEEDED",
          "Electric master|ON (checked)",
          "Engine master|ON (checked)",
          "# No start:",
          "Fuel selector|EMERGENCY",
          "# Still no start:",
          "Flaps|UP",
          "> Continue with Emergency Landing (Engine Off)",
        ],
      },
      {
        name: "Emergency Landing (Engine Off)",
        items: [
          "Glide speed|88 KIAS",
          "ATC|ADVISED (7700, mayday)",
          "Backrests|UPRIGHT",
          "Engine master|OFF",
          "Fuel transfer|OFF",
          "Fuel pumps|OFF",
          "Fuel selector|OFF",
          "Avionics master|OFF",
          "Harnesses|TIGHT",
          "> On final, landing assured",
          "Flaps|T/O or LDG",
          "Electric master|OFF",
          "Approach speed|69-78 KIAS by mass",
        ],
      },
      {
        name: "Engine Fire In Flight",
        items: [
          "Cabin heat|OFF",
          "Canopy|UNLATCH if needed",
          "> Pick a landing area; when sure of reaching it:",
          "Fuel selector|OFF",
          "Power lever|MAX",
          "Emergency windows|OPEN if needed",
          "> Continue with Emergency Landing (Engine Off)",
        ],
      },
      {
        name: "Electrical Fire / Smoke In Flight",
        items: [
          "Emergency switch|ON",
          "Avionics master|OFF",
          "Electric master|OFF",
          "Cabin heat|OFF",
          "Emergency window|OPEN if needed",
          "Canopy|UNLATCH if needed",
          "> Land as soon as possible",
        ],
      },
      {
        name: "Fire / Smoke On Ground",
        items: ["Engine master|OFF", "Fuel selector|OFF", "Brakes|APPLY", "Electric master|OFF", "Canopy|OPEN", "> Leave the airplane"],
      },
      {
        name: "Fire / Smoke During Take-Off",
        items: [
          "# Runway left: abort",
          "Power lever|IDLE",
          "Brakes|AS NEEDED",
          "Engine master|OFF",
          "# Continuing:",
          "Cabin heat|OFF",
          "Airspeed|72 KIAS",
          "Emergency window|OPEN if needed",
          "Flaps|CHECK position",
          "> Land as soon as possible",
        ],
      },
      {
        name: "Total Electrical Failure",
        items: [
          "Circuit breakers|ALL IN",
          "Essential bus|ON",
          "# Not restored:",
          "Emergency switch|ON",
          "Flood light|ON if needed",
          "Power|SET by lever position and sound",
          "Flaps|CHECK position",
          "> Land at the nearest suitable airfield",
        ],
      },
      {
        name: "Engine Troubleshooting",
        items: [
          "Airspeed|88 KIAS",
          "Power lever|MAX",
          "Circuit breakers|CHECK, reset",
          "ECU voter|A then B",
          "ECU voter|AUTO",
          "Fuel selector|EMERGENCY",
          "Fuel selector|NORMAL",
          "Alternate air|OPEN",
          "Power|AS NEEDED",
          "> Engine recovers: land as soon as practical",
          "> Not recovered: prepare for engine failure",
        ],
      },
    ],
  },
  {
    name: "Abnormal Procedures",
    lists: [
      {
        name: "ENG TEMP (Coolant High)",
        items: [
          "COOL LVL caution|CHECKED",
          "# COOL LVL out, in the climb:",
          "Power|-10%",
          "Airspeed|+10 KIAS",
          "# COOL LVL out, in cruise:",
          "Power|REDUCE",
          "Airspeed|INCREASE, descend if needed",
          "# COOL LVL on:",
          "Power|REDUCE",
          "> Expect coolant loss; prepare for an emergency landing",
        ],
      },
      {
        name: "OIL TEMP (Oil Temperature High)",
        items: ["Oil pressure|CHECKED", "Power|REDUCE", "Airspeed|INCREASE", "> Low oil pressure too: prepare for engine failure"],
      },
      {
        name: "OIL PRES (Oil Pressure Low)",
        items: ["Power|REDUCE", "> Expect oil loss and engine failure", "> Land at the nearest suitable airfield"],
      },
      {
        name: "GBOX TEMP (Gearbox Temperature High)",
        items: ["Power|REDUCE", "Airspeed|INCREASE", "> Still red: land at the nearest suitable airfield"],
      },
      {
        name: "FUEL TEMP (Fuel Temperature High)",
        items: ["Power|REDUCE", "Airspeed|INCREASE", "Fuel transfer|CONSIDER aux to main", "> Still red: land at the nearest suitable airfield"],
      },
      {
        name: "FUEL PRESS (Fuel Pressure Low)",
        items: ["Fuel quantity|CHECKED", "Fuel selector|NORMAL (checked)", "Fuel pumps|ON", "# Warning stays:", "Fuel selector|EMERGENCY", "Fuel pumps|OFF", "> Still on: prepare for engine failure"],
      },
      {
        name: "ALTN FAIL (Alternator Failed)",
        items: [
          "Circuit breakers|CHECKED",
          "Essential bus|ON",
          "Unneeded electrical loads|OFF",
          "> Battery lasts about 30 min",
          "> Land at the nearest suitable airfield",
        ],
      },
      {
        name: "ALTN AMPS (High Current)",
        items: ["Electrical loads|REDUCE", "> Not cleared: land at the nearest suitable airfield"],
      },
      {
        name: "STARTER (Starter Engaged)",
        items: ["Power lever|IDLE", "Engine master|OFF", "Electric master|OFF"],
      },
      {
        name: "DOOR OPEN (Doors Unlocked)",
        items: ["Airspeed|REDUCE", "Canopy, rear door|CHECK visually", "> Unlocked: stay below 140 KIAS and land", "> Do not try to latch the rear door in flight"],
      },
      {
        name: "Icing Encountered",
        items: ["> Leave the icing area; advise ATC", "Pitot heat|ON", "Cabin heat|ON", "Cabin air|DEFROST", "RPM|INCREASE, vary from time to time", "Alternate air|OPEN", "Emergency windows|OPEN if needed"],
      },
      {
        name: "Fuel Transfer Pump Failure",
        items: ["Fuel transfer pump circuit breaker|CHECKED", "> Plan with main tank fuel only"],
      },
      {
        name: "Carbon Monoxide Suspected",
        items: ["Cabin heat|OFF", "Ventilation|OPEN", "Emergency windows|OPEN", "> Land as soon as practical"],
      },
      {
        name: "Defective Brakes / Tire",
        items: ["> Land on the side of the good wheel; hold aileron toward it", "> Brakes failed: use the longest runway, shut down before the end if needed"],
      },
    ],
  },
];
