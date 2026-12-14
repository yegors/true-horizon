#pragma once
// The aircraft profiles the firmware carries, as their text files have them (firmware/panel/aircraft/).
// Written by tools/aircraft.py: change the files and run it, not this.
namespace builtinaircraft {
struct File {
  const char* id;
  const char* text;
};
constexpr File files[] = {
    {"DA40NG", R"profile(# Diamond DA40 NG, a True Horizon aircraft profile (docs/guides/aircraft-profiles.md).
# From the Airplane Flight Manual, Doc. 6.01.15-E, Revision 3 (1 July 2014). That is not the
# current revision: check every figure against the manual and supplements for your aircraft.
true-horizon-aircraft 1
name          Diamond DA40 NG
short         DA40 NG
type          DA40
manual        DA 40 NG AFM, Doc. 6.01.15-E, Rev. 3
engine        Austro Engine E4-A
fuel          Jet A, Jet A-1

# Speeds, knots indicated (KIAS).
vs0           60    # Stall, flaps LDG, 1,310 kg (5.3.5): the bottom of the white arc.
vs1           66    # Stall, flaps UP, 1,310 kg: the bottom of the green arc.
vfe           98    # Flaps LDG (2.2): the top of the white arc.
vfe-takeoff   110   # Flaps T/O (2.2).
takeoff-flaps T/O
vno           130   # The top of the green arc.
vne           172
vo            113   # Operating manoeuvring speed above 1,180 kg (2.2). No VA is published.
vr            67    # Flaps T/O, 1,280 kg and above (4A.2, 5.3.7). Lighter is slower.
vy            72    # Flaps T/O, the take-off climb (4A.5.8, 5.3.8). No VX is published.
vref          77    # Final approach, flaps LDG, 1,280 kg (4A.5.12, 4B.7).
vg            88    # Best glide angle, flaps UP, one speed for every mass (3.1.2).
flc-climb     88    # Cruise climb, flaps UP (4A.2, 5.3.9).
flc-descent   120   # Not in the manual: under VNO, with room for turbulence.

glide-ratio   9.7   # 1.59 NM for each 1,000 ft, still air, propeller windmilling (3.6, 5.3.15).
                    # 9.4 without wheel fairings.
glide-arrival-ft 1000   # Not in the manual: about what a full turn at 30 degrees of bank costs.
crosswind-kt  25    # Demonstrated (section 5, page 5-10).
ceiling-ft    16400 # Maximum operating altitude (2.11).

mass-kg       1310  # Maximum take-off mass with MAM 40-662 (2.7); 1,280 without it.
landing-mass-kg 1216  # Maximum landing mass (2.7); 1,280 with MAM 40-574.
wing-area-m2  13.244
power-kw      123.5 # Maximum take-off power, 5 minutes (2.4). Continuous: 92 %.
max-rpm       2300  # Propeller, take-off, 5 minutes (2.4). Continuous: 2,100.
propeller     Constant speed  # mt MTV-6-R/190-69, three blades (2.4).
turbo-to-ft   16400 # Not in the manual: the simulator holds full power to the ceiling.
usable-fuel-gal 28  # Standard tanks, 2 x 14.0 (2.14). 39 with the long-range tanks.
fuel-total-gal 30   # 2 x 15.0 (2.14). 41 with the long-range tanks.
load-limits   3.8 -1.52   # At VO, flaps UP (2.10).
load-limit-flaps 2.0      # Flaps T/O or LDG.

# Cruise, 1,310 kg, the ISA column (5.3.11): pressure altitude ft, % power, KTAS, US gal/h.
cruise-row    2000   60  113  5.1
cruise-row    2000   75  125  6.6
cruise-row    4000   60  114  5.1
cruise-row    6000   75  129  6.6
cruise-row    8000   60  118  5.1
cruise-row    8000   75  131  6.6
cruise-row    10000  75  134  6.6
cruise-row    12000  60  122  5.1

# Take-off, flaps T/O, 1,310 kg, VR 67, 72 KIAS at 50 ft, MAX power, dry, paved, level, no wind,
# the ISA column (5.3.7): pressure altitude ft, ground roll and to 50 ft, metres.
takeoff-row-m 0      397  590
takeoff-row-m 1000   418  616
takeoff-row-m 2000   439  646
takeoff-row-m 3000   463  677
takeoff-row-m 4000   490  708
takeoff-row-m 5000   519  745
takeoff-row-m 6000   549  783
takeoff-row-m 7000   585  828
takeoff-row-m 8000   628  881
takeoff-row-m 9000   674  937
takeoff-row-m 10000  729  1000

# Cruise climb, flaps UP, 88 KIAS, 92 % power, 1,310 kg, the ISA column (5.3.9):
# pressure altitude ft, rate of climb ft/min.
climb-kt      88
climb-power   92
climb-row     0      651
climb-row     2000   644
climb-row     4000   633
climb-row     6000   621
climb-row     8000   609
climb-row     10000  596
climb-row     12000  581
climb-row     14000  568
climb-row     16000  561
climb-row     16400  546

# Landing, flaps LDG, 1,310 kg, VREF 77, power idle, dry, paved, level, no wind, the ISA column
# (5.3.12): pressure altitude ft, ground roll and over a 50 ft obstacle, metres.
landing-row-m 0      318  650
landing-row-m 1000   327  660
landing-row-m 2000   336  670
landing-row-m 3000   345  681
landing-row-m 4000   356  692
landing-row-m 5000   366  704
landing-row-m 6000   378  717
landing-row-m 7000   404  746
landing-row-m 8000   452  806
landing-row-m 9000   508  875
landing-row-m 10000  565  936
unpaved-roll  0.45  # Grass: 30 % more ground roll up to 5 cm, at least 45 % longer.
landing-distance-ft 2150   # 650 m (2,133 ft), entered as the next 50 ft above it.
)profile"},
    {"C172S", R"profile(# Cessna 172S Skyhawk SP, a True Horizon aircraft profile (docs/guides/aircraft-profiles.md).
# From the Pilot's Operating Handbook as copied in the Information Manuals 172SIMAUS (NAV III,
# Rev. 3, 2006) and 172SPHUS (Rev. 5, 2004), which agree. They are not kept current: check
# every figure against the POH and supplements carried in your aircraft.
true-horizon-aircraft 1
name          Cessna 172S Skyhawk SP
short         C172S
type          C172
manual        Cessna 172S POH, 172SPHUS / 172SIMAUS
engine        Lycoming IO-360-L2A
fuel          100LL, 100

# Speeds, knots indicated (KIAS), at 2,550 lb.
vs0           40    # Stall, flaps FULL (figure 5-3): the bottom of the white arc (figure 2-2).
vs1           48    # Stall, flaps UP: the bottom of the green arc.
vfe           85    # Flaps 10 to FULL (figure 2-1): the top of the white arc.
vfe-takeoff   110   # Flaps 10 degrees (figure 2-1): take-off flaps are 0 to 10.
takeoff-flaps 10
vno           129   # The top of the green arc.
vne           163
va            105   # At 2,550 lb (figure 2-1). 98 at 2,200 lb, 90 at 1,900 lb.
vr            55    # "Lift nosewheel at 55 KIAS", normal take-off (section 4).
vx            62    # At sea level (section 4),
vx-high       10000 67  # and 67 at 10,000 ft.
vy            74    # At sea level (section 4),
vy-high       10000 72  # and 72 at 10,000 ft.
vref          65    # The middle of the normal approach, flaps FULL, 60 to 70 (section 4).
                    # Short field: 61.
vg            68    # Flaps UP (section 3).
flc-climb     74    # VY: the speed of the climb table below. Normal climb is 75 to 85.
flc-descent   110   # Not in the handbook: under VNO, with room for turbulence.

glide-ratio   9.1   # Read from the maximum glide chart (figure 3-1): about 18 NM from 12,000 ft,
                    # 68 KIAS, propeller windmilling, flaps UP, no wind.
glide-arrival-ft 1000   # Not in the handbook: a circuit's worth.
crosswind-kt  15    # Demonstrated (section 4).
ceiling-ft    14000 # Service ceiling (introduction).

mass-lb       2550  # Maximum take-off and landing, normal category (page 2-8).
landing-mass-lb 2550
wing-area-sqft 174
power-hp      180   # (page 2-6)
max-rpm       2700  # (page 2-6)
propeller     Fixed pitch  # McCauley 1A170E/JHA7660, two blades (page 2-6).
usable-fuel-gal 53  # (page 2-16)
fuel-total-gal 56   # 2 x 28.0, 3.0 unusable (page 2-16).
load-limits   3.8 -1.52   # Normal category, flaps UP (page 2-11). Utility: +4.4 and -1.76.
load-limit-flaps 3.0

# Cruise, 2,550 lb, recommended lean, the standard temperature column (figure 5-8): pressure
# altitude ft, % power, KTAS, US gal/h.
cruise-row    2000   73  115  9.9   # 2,500 RPM
cruise-row    4000   61  109  8.5   # 2,400
cruise-row    6000   65  114  9.0   # 2,500
cruise-row    6000   73  119  9.9   # 2,600
cruise-row    8000   54  106  7.8   # 2,400
cruise-row    8000   72  122  9.9   # 2,650
cruise-row    10000  51  104  7.5   # 2,400
cruise-row    10000  64  117  9.0   # 2,600

# Short-field take-off, flaps 10, 2,550 lb, lift-off 51 KIAS, 56 at 50 ft, paved, level, dry, no
# wind (figure 5-5), at standard temperature (worked out between the printed columns, rounded up;
# at 8,000 ft the 0 degree column): pressure altitude ft, ground roll and to 50 ft, feet.
takeoff-row-ft 0     960  1633
takeoff-row-ft 1000  1034 1759
takeoff-row-ft 2000  1119 1905
takeoff-row-ft 3000  1206 2065
takeoff-row-ft 4000  1305 2243
takeoff-row-ft 5000  1410 2445
takeoff-row-ft 6000  1531 2673
takeoff-row-ft 7000  1659 2936
takeoff-row-ft 8000  1820 3265
unpaved-takeoff 0.15  # Dry grass: 15 % of the ground roll added.

# Maximum rate of climb, flaps UP, full throttle, 2,550 lb (figure 5-6), at standard temperature
# (worked out between the printed columns, rounded down): pressure altitude ft, ft/min.
climb-kt      74
climb-row     0      728
climb-row     2000   656
climb-row     4000   596
climb-row     6000   504
climb-row     8000   407
climb-row     10000  314
climb-row     12000  221

# Short-field landing, flaps FULL, 61 KIAS at 50 ft, power off, maximum braking, paved, level,
# dry, no wind, 2,550 lb (figure 5-11), at standard temperature (worked out between the printed
# columns, rounded up; at 8,000 ft the 0 degree column): pressure altitude ft, ground roll and
# over a 50 ft obstacle, feet.
landing-row-ft 0     575  1335
landing-row-ft 1000  591  1361
landing-row-ft 2000  612  1389
landing-row-ft 3000  628  1421
landing-row-ft 4000  648  1450
landing-row-ft 5000  668  1480
landing-row-ft 6000  688  1512
landing-row-ft 7000  708  1550
landing-row-ft 8000  735  1585
unpaved-roll  0.45  # Dry grass: 45 % of the ground roll added.
landing-distance-ft 1350   # 1,335 ft, entered as the next 50 ft above it.
)profile"},
    {"PA28-181", R"profile(# Piper PA-28-181 Archer III, a True Horizon aircraft profile (docs/guides/aircraft-profiles.md).
# From the Pilot's Operating Handbook, Report VB-2266 (issued 16 April 2013, revised 22 April 2013),
# for the G1000 Archer III, serial numbers 2843701 and up. Piper gives its performance as graphs:
# the tables below were read from them at the standard-temperature line, at 2,550 lb and no wind,
# and are no better than a graph can be read. Check every figure against the POH and supplements
# carried in your aircraft.
true-horizon-aircraft 1
name          Piper PA-28-181 Archer III
short         PA-28-181
type          P28A
manual        Archer III POH, VB-2266 (2013)
engine        Lycoming O-360-A4M
fuel          100LL, 100

# Speeds, knots indicated (KIAS), at 2,550 lb.
vs0           45    # Stall, flaps 40 (3.3): the bottom of the white arc (2.5).
vs1           50    # Stall, flaps up (3.3): the bottom of the green arc.
vfe           102   # Any flap setting (2.3): the top of the white arc.
takeoff-flaps 25    # Short field, the second notch (4.5). Normal take-off: flaps up.
vno           125   # The top of the green arc (2.3).
vne           154
vo            113   # Operating manoeuvring speed at 2,550 lb; 98 at 1,917 lb (2.3). No VA is published.
vr            60    # Normal take-off, flaps up (4.5). Short field: 55, with flaps 25.
vx            64    # (4.3) No change with altitude is published.
vy            76    # (4.3) No change with altitude is published.
vref          66    # Final approach, flaps 40 (4.3, 4.5). Initial approach: 75.
vg            76    # Power-off glide, flaps up, 2,550 lb (3.3). The only glide speed given.
flc-climb     87    # En-route climb (4.5).
flc-descent   110   # Not in the handbook: under VNO, with room for turbulence.

glide-ratio   11.3  # The glide chart's example (figure 5-33): 11.2 NM from 6,000 ft, 76 KIAS, flaps
                    # up, power off, no wind. The chart is drawn at 2,250 lb.
glide-arrival-ft 1000   # Not in the handbook: a circuit's worth.
crosswind-kt  17    # Demonstrated (4.3).
ceiling-ft    14085 # Service ceiling (figure 5-15). Absolute: 16,400.

mass-lb       2550  # Maximum take-off and landing, normal category (2.11). Utility: 2,130.
landing-mass-lb 2550
wing-area-sqft 170  # Not in VB-2266, which gives 15.0 lb/sq ft at 2,550 lb (1.17); 170.0 in the
                    # Archer II POH, VB-790.
power-hp      180   # (1.3, 2.7)
max-rpm       2700  # (2.7)
propeller     Fixed pitch  # Sensenich 76EM8S14-0-62, two blades (1.5).
usable-fuel-gal 48  # 2 x 24.0 (2.21).
fuel-total-gal 50   # (2.21)
load-limits   3.8 -1.5    # Normal category (2.17). Utility: +4.4 and -1.7.

# Cruise, 2,550 lb, wheel fairings on (figures 5-20 to 5-20b): pressure altitude ft, % power,
# KTAS, US gal/h. The handbook prints the true airspeed at ISA - 15 and ISA + 30 degrees; at
# standard temperature it is a third of the way between, rounded down (at 10,000 ft it is printed).
# Fuel by the tables' heads: 55 and 65 % best economy, 75 % best power.
cruise-row    2000   55  106  8.2
cruise-row    2000   65  115  9.5
cruise-row    4000   75  124  11.0
cruise-row    6000   55  107  8.2
cruise-row    6000   65  117  9.5
cruise-row    6000   75  126  11.0
cruise-row    10000  55  108  8.2
cruise-row    10000  65  119  9.5

# Climb, flaps up, 76 KIAS, full throttle, 2,550 lb, the standard-temperature line of figure 5-15,
# rounded down: pressure altitude ft, ft/min.
climb-kt      76
climb-row     0      690
climb-row     2000   606
climb-row     4000   522
climb-row     6000   436
climb-row     8000   349
climb-row     10000  264
climb-row     12000  178

# Short-field take-off, flaps 25, rotation 55, 60 KIAS at 50 ft, 2,550 lb, full throttle before
# brake release, paved, level, dry, no wind (figures 5-7 and 5-11), rounded up to 10 ft: pressure
# altitude ft, ground roll and to 50 ft, feet.
takeoff-row-ft 0     1140 1610
takeoff-row-ft 2000  1320 1850
takeoff-row-ft 4000  1500 2100
takeoff-row-ft 6000  1710 2400
takeoff-row-ft 8000  1970 2740

# Landing, flaps 40, 66 KIAS, power off, maximum braking, paved, level, dry, no wind, 2,550 lb
# (figures 5-35 and 5-37; the graphs end at 7,000 ft), rounded up to 10 ft: pressure altitude ft,
# ground roll and over a 50 ft obstacle, feet.
landing-row-ft 0     920  1410
landing-row-ft 2000  970  1450
landing-row-ft 4000  1020 1510
landing-row-ft 6000  1090 1580
landing-row-ft 7000  1130 1610
unpaved-roll  0.45  # Not in the handbook: the panel's own allowance, as with the line left out.
landing-distance-ft 1450   # 1,410 ft, entered as the next 50 ft above it.
)profile"},
};
constexpr unsigned count = sizeof(files) / sizeof(*files);
}  // namespace builtinaircraft
