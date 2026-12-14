#pragma once
// TSO-C151c Appendix 3 section 6: known accident cases. Class C has the applicant choose them from the NTSB's
// general aviation accidents and construct each flight from what is known. Seven here, every figure from the
// NTSB's final report or its public docket (data.ntsb.gov, the accident number is the key): five with the
// aircraft's own record or the radar's, two straight lines built from the report's speed, track and
// altitude. Each is flown again over the store, the look-ahead asked once a second as the panel asks it,
// and from the first PULL UP the recovery section 6.2 prescribes is worked out: a second's delay, a pull of
// a quarter g more to a climb of 6 degrees, straight ahead at the speed then. It must clear the ground the
// aircraft hit. Included by tests/TerrainScenes.cpp; it takes the full store.

struct AccidentPoint {
  float s;  // Seconds from the first point kept.
  double latitude, longitude;
  float altitudeFt;
};

// WPR20FA063: the GTN 750's own record (docket item 11717413), every 5 s of its last 3 minutes; GPS altitude.
const AccidentPoint billings[] = {
    {0.0f, 46.174271, -108.226761, 4793}, {5.0f, 46.175796, -108.229980, 4787},
    {10.0f, 46.177292, -108.233269, 4790}, {15.0f, 46.178749, -108.236565, 4791},
    {20.0f, 46.180199, -108.239876, 4793}, {25.0f, 46.181622, -108.243225, 4799},
    {30.0f, 46.183056, -108.246567, 4791}, {35.0f, 46.184479, -108.249931, 4799},
    {40.0f, 46.185909, -108.253296, 4796}, {45.0f, 46.187355, -108.256660, 4796},
    {50.0f, 46.188801, -108.260040, 4796}, {55.0f, 46.190273, -108.263428, 4788},
    {60.0f, 46.191742, -108.266815, 4784}, {65.0f, 46.193199, -108.270210, 4782},
    {70.0f, 46.194649, -108.273598, 4786}, {75.0f, 46.196095, -108.276993, 4781},
    {80.0f, 46.197525, -108.280403, 4788}, {85.0f, 46.198944, -108.283836, 4782},
    {90.0f, 46.200359, -108.287300, 4791}, {95.0f, 46.201759, -108.290726, 4801},
    {100.0f, 46.203159, -108.294182, 4791}, {105.0f, 46.204582, -108.297653, 4795},
    {110.0f, 46.205978, -108.301117, 4795}, {115.0f, 46.207386, -108.304573, 4799},
    {120.0f, 46.208790, -108.308075, 4791}, {125.0f, 46.210209, -108.311577, 4795},
    {130.0f, 46.211620, -108.315094, 4794}, {135.0f, 46.213032, -108.318619, 4792},
    {140.0f, 46.214474, -108.322105, 4799}, {145.0f, 46.215939, -108.325600, 4786},
    {150.0f, 46.217403, -108.329102, 4786}, {155.0f, 46.218880, -108.332573, 4797},
    {160.0f, 46.220360, -108.336052, 4792}, {165.0f, 46.221836, -108.339516, 4787},
    {170.0f, 46.223316, -108.343010, 4785}, {175.0f, 46.224800, -108.346497, 4787},
    {180.0f, 46.226276, -108.349983, 4792},
};
// CEN22FA069: the GTN 750's record (docket item 14282007), every 3 s of its last 2.5 minutes, GPS altitude;
// then the ADS-B reports after it ended (item 14930895), geometric altitude.
const AccidentPoint steamboat[] = {
    {0.0f, 40.437588, -106.818268, 9418}, {3.0f, 40.438938, -106.818230, 9373},
    {6.0f, 40.440315, -106.818214, 9323}, {9.0f, 40.441727, -106.818214, 9267},
    {12.0f, 40.443127, -106.818375, 9213}, {15.0f, 40.444481, -106.818764, 9154},
    {18.0f, 40.445766, -106.819389, 9101}, {21.0f, 40.446980, -106.820175, 9061},
    {24.0f, 40.448147, -106.820984, 9047}, {27.0f, 40.449276, -106.821754, 9016},
    {30.0f, 40.450401, -106.822502, 8970}, {33.0f, 40.451523, -106.823250, 8920},
    {36.0f, 40.452633, -106.823997, 8878}, {39.0f, 40.453732, -106.824738, 8849},
    {42.0f, 40.454807, -106.825485, 8827}, {45.0f, 40.455856, -106.826202, 8802},
    {48.0f, 40.456882, -106.826920, 8772}, {51.0f, 40.457901, -106.827637, 8729},
    {54.0f, 40.458916, -106.828316, 8688}, {57.0f, 40.459934, -106.829010, 8653},
    {60.0f, 40.460926, -106.829674, 8628}, {63.0f, 40.461887, -106.830338, 8600},
    {66.0f, 40.462818, -106.831062, 8559}, {69.0f, 40.463760, -106.831825, 8506},
    {72.0f, 40.464703, -106.832634, 8446}, {75.0f, 40.465683, -106.833511, 8390},
    {78.0f, 40.466675, -106.834450, 8341}, {81.0f, 40.467678, -106.835457, 8295},
    {84.0f, 40.468704, -106.836533, 8265}, {87.0f, 40.469795, -106.837524, 8255},
    {90.0f, 40.470959, -106.838432, 8250}, {93.0f, 40.472137, -106.839294, 8247},
    {96.0f, 40.473305, -106.840096, 8239}, {99.0f, 40.474453, -106.840836, 8244},
    {102.0f, 40.475529, -106.841599, 8248}, {105.0f, 40.476433, -106.842484, 8251},
    {108.0f, 40.477131, -106.843590, 8206}, {111.0f, 40.477612, -106.844902, 8125},
    {114.0f, 40.477924, -106.846390, 8019}, {117.0f, 40.478065, -106.848030, 7926},
    {120.0f, 40.478043, -106.849739, 7894}, {123.0f, 40.477890, -106.851341, 7938},
    {126.0f, 40.477566, -106.852844, 7979}, {129.0f, 40.477005, -106.854233, 7992},
    {132.0f, 40.476219, -106.855522, 7994}, {135.0f, 40.475239, -106.856720, 7993},
    {138.0f, 40.474033, -106.857727, 7988}, {141.0f, 40.472675, -106.858559, 8002},
    {144.0f, 40.471245, -106.859245, 8062}, {147.0f, 40.469730, -106.859650, 8138},
    {150.0f, 40.468140, -106.859741, 8184}, {151.0f, 40.468268, -106.859744, 8150},
    {152.1f, 40.467582, -106.859744, 8150}, {153.2f, 40.466981, -106.859636, 8150},
    {154.2f, 40.466423, -106.859572, 8150}, {155.3f, 40.465822, -106.859400, 8125},
    {156.3f, 40.465157, -106.859250, 8125}, {157.4f, 40.464513, -106.859078, 8125},
    {158.5f, 40.463784, -106.858885, 8100}, {159.5f, 40.463140, -106.858649, 8100},
    {160.5f, 40.462561, -106.858456, 8125}, {161.5f, 40.461917, -106.858220, 8125},
    {162.5f, 40.461273, -106.857920, 8125}, {163.5f, 40.460587, -106.857662, 8125},
};
// ERA20FA014: the radar returns of the last 200 s (docket item 11607524); Mode C altitude.
const AccidentPoint raleigh[] = {
    {0.0f, 35.789490, -78.665443, 1750}, {5.0f, 35.790298, -78.667130, 1675}, {10.0f, 35.791080, -78.670326, 1600},
    {12.0f, 35.790749, -78.671013, 1575}, {14.0f, 35.791500, -78.672394, 1525},
    {19.0f, 35.792809, -78.675262, 1450}, {24.0f, 35.794460, -78.677818, 1300},
    {24.0f, 35.794460, -78.677803, 1275}, {28.0f, 35.796181, -78.679916, 1200},
    {33.0f, 35.797901, -78.682320, 1150}, {36.0f, 35.798580, -78.683243, 1150},
    {37.0f, 35.799141, -78.684097, 1200}, {42.0f, 35.800499, -78.686401, 1275},
    {47.0f, 35.801891, -78.688499, 1275}, {48.0f, 35.801849, -78.688553, 1275},
    {51.0f, 35.802811, -78.690048, 1275}, {56.0f, 35.804161, -78.692131, 1275},
    {61.0f, 35.805641, -78.694191, 1350}, {65.0f, 35.806931, -78.696053, 1375},
    {70.0f, 35.808430, -78.698097, 1400}, {72.0f, 35.808819, -78.698669, 1400},
    {74.0f, 35.809761, -78.699829, 1400}, {79.0f, 35.811371, -78.701889, 1400},
    {84.0f, 35.813049, -78.704147, 1375}, {84.0f, 35.813049, -78.704117, 1400},
    {88.0f, 35.814701, -78.706253, 1375}, {93.0f, 35.816380, -78.708763, 1300},
    {96.0f, 35.817360, -78.710114, 1275}, {98.0f, 35.817959, -78.711159, 1275},
    {102.0f, 35.819550, -78.713821, 1250}, {107.0f, 35.821270, -78.716309, 1200},
    {108.0f, 35.821331, -78.716522, 1175}, {111.0f, 35.822620, -78.718391, 1150},
    {116.0f, 35.824249, -78.720711, 1100}, {120.0f, 35.825298, -78.722298, 1075},
    {125.0f, 35.827339, -78.724876, 1000}, {130.0f, 35.829060, -78.727020, 975},
    {132.0f, 35.829651, -78.727768, 925}, {135.0f, 35.830681, -78.728951, 925},
    {139.0f, 35.832420, -78.731033, 925}, {144.0f, 35.834099, -78.732986, 925},
    {144.0f, 35.833839, -78.732750, 925}, {148.0f, 35.835510, -78.734657, 925},
    {153.0f, 35.837269, -78.736763, 975}, {156.0f, 35.838070, -78.737701, 975},
    {158.0f, 35.838730, -78.738480, 975}, {162.0f, 35.840469, -78.740494, 975},
    {167.0f, 35.842232, -78.742531, 975}, {168.0f, 35.842468, -78.742844, 975},
    {171.0f, 35.843712, -78.744476, 975}, {176.0f, 35.845360, -78.746590, 900},
    {180.0f, 35.846291, -78.747833, 850}, {185.0f, 35.848240, -78.750343, 750},
    {190.0f, 35.849850, -78.752319, 725}, {195.0f, 35.851440, -78.754181, 725},
    {199.0f, 35.852890, -78.755783, 675},
};
// WPR16FA111: the radar returns of the last 3 minutes (docket item 40461420); Mode C altitude.
const AccidentPoint altadena[] = {
    {0.0f, 34.139759, -118.238251, 4050}, {4.0f, 34.142181, -118.235680, 4050},
    {9.0f, 34.144482, -118.233192, 4050}, {14.0f, 34.146770, -118.230453, 4050},
    {18.0f, 34.149139, -118.227707, 4050}, {23.0f, 34.151340, -118.225082, 4050},
    {27.0f, 34.153549, -118.222527, 4050}, {32.0f, 34.156090, -118.220100, 4050},
    {37.0f, 34.158470, -118.217697, 4050}, {41.0f, 34.160831, -118.215233, 4050},
    {55.0f, 34.168018, -118.207916, 4050}, {60.0f, 34.170441, -118.205383, 4050},
    {64.0f, 34.172890, -118.203018, 4050}, {69.0f, 34.175442, -118.200607, 4050},
    {74.0f, 34.177952, -118.198151, 4050}, {78.0f, 34.180309, -118.195618, 4050},
    {83.0f, 34.182758, -118.193024, 4050}, {88.0f, 34.185162, -118.190598, 4050},
    {92.0f, 34.187561, -118.188057, 4050}, {97.0f, 34.190159, -118.185768, 4050},
    {101.0f, 34.192539, -118.183388, 4050}, {106.0f, 34.195011, -118.180901, 4050},
    {111.0f, 34.197369, -118.178452, 4050}, {115.0f, 34.199692, -118.175858, 4050},
    {124.0f, 34.203999, -118.170662, 4050}, {129.0f, 34.206211, -118.167976, 4050},
    {134.0f, 34.208641, -118.165413, 4050}, {138.0f, 34.210979, -118.162827, 4050},
    {148.0f, 34.215870, -118.157898, 4050}, {152.0f, 34.218380, -118.155380, 4050},
    {157.0f, 34.220871, -118.152786, 4050}, {161.0f, 34.223339, -118.150429, 4050},
    {166.0f, 34.225868, -118.147980, 4050}, {171.0f, 34.228401, -118.145554, 4050},
    {175.0f, 34.230930, -118.143143, 4050},
};
// IAD05MA006: the long-range radar returns of table 3 of the NTSB's radar study (docket item 40224900);
// Mode C altitude, to 100 ft.
const AccidentPoint stuart[] = {
    {0.0f, 36.665833, -80.105722, 1400}, {11.8f, 36.669500, -80.113806, 1400}, {23.5f, 36.673222, -80.121889, 1500},
    {35.3f, 36.678778, -80.128611, 1500}, {47.1f, 36.681056, -80.133417, 1500},
    {58.8f, 36.684889, -80.141361, 1500}, {70.6f, 36.689750, -80.146361, 1500},
    {105.9f, 36.698278, -80.168167, 1800}, {117.6f, 36.701500, -80.174417, 2000},
    {129.4f, 36.703028, -80.182056, 2100}, {141.1f, 36.706250, -80.192778, 2400},
};

struct AccidentCase {
  const char* number;
  const char* what;
  std::vector<AccidentPoint> points;
  double siteLatitude, siteLongitude;  // The accident site, as the NTSB gives it.
  float siteFt;                        // Its elevation as the NTSB gives it; NAN when it gives none.
  float aboveFt;                       // What stood on the ground there and was hit first: trees, a tower's wire.
  float spanS;                         // The track, speed and vertical speed are taken over this long.
  bool turning;                        // The turn rate is given to the look-ahead, as the panel's gyro gives it.
  const char* constructed;             // What was constructed, not recorded. Null: flown from the record.
  const char* beyond = nullptr;        // Why no alert is expected: an accident outside what the function covers.
};

// A straight line into the site on a true track, `seconds` long: for the cases with no points on record.
std::vector<AccidentPoint> straightInto(double latitude, double longitude, float trueTrack, float knots, float fpm,
                                        float endFt, float seconds) {
  float nm = knots * seconds / 3600, t = trueTrack * 0.0174533f;
  double fromLatitude = latitude - nm * cosf(t) / 60,
         fromLongitude = longitude - nm * sinf(t) / (60 * cos(latitude * 0.017453292519943295));
  return {{0, fromLatitude, fromLongitude, endFt - fpm * seconds / 60}, {seconds, latitude, longitude, endFt}};
}

namespace accident {
struct State {
  double latitude, longitude;
  float altitudeFt, track, knots, fpm, turnRate;
};
inline double northNm(double fromLatitude, double toLatitude) { return (toLatitude - fromLatitude) * 60; }
inline double eastNm(double latitude, double fromLongitude, double toLongitude) {
  return (toLongitude - fromLongitude) * 60 * cos(latitude * 0.017453292519943295);
}
// The record at a time: between its points, and on past the last one as it was going over the span before.
void placeAt(const AccidentCase& c, float s, double& latitude, double& longitude, float& altitudeFt) {
  const auto& p = c.points;
  if (s >= p.back().s) {
    size_t k = p.size() - 1;
    while (k > 0 && p.back().s - p[k - 1].s < c.spanS && k > 1) k--;
    const AccidentPoint& a = p[k - 1];
    float f = (s - p.back().s) / (p.back().s - a.s);
    latitude = p.back().latitude + (p.back().latitude - a.latitude) * f;
    longitude = p.back().longitude + (p.back().longitude - a.longitude) * f;
    altitudeFt = p.back().altitudeFt + (p.back().altitudeFt - a.altitudeFt) * f;
    return;
  }
  size_t i = 1;
  while (i + 1 < p.size() && p[i].s < s) i++;
  float f = constrain((s - p[i - 1].s) / (p[i].s - p[i - 1].s), 0.f, 1.f);
  latitude = p[i - 1].latitude + (p[i].latitude - p[i - 1].latitude) * f;
  longitude = p[i - 1].longitude + (p[i].longitude - p[i - 1].longitude) * f;
  altitudeFt = p[i - 1].altitudeFt + (p[i].altitudeFt - p[i - 1].altitudeFt) * f;
}
float trackOver(const AccidentCase& c, float from, float to) {
  double la0, lo0, la1, lo1;
  float ft;
  placeAt(c, from, la0, lo0, ft);
  placeAt(c, to, la1, lo1, ft);
  return approach::bearingOf(float(eastNm(la0, lo0, lo1)), float(northNm(la0, la1)));
}
State stateAt(const AccidentCase& c, float s) {
  State st{};
  float half = c.spanS / 2, ft0, ft1;
  double la0, lo0, la1, lo1;
  placeAt(c, s, st.latitude, st.longitude, st.altitudeFt);
  placeAt(c, s - half, la0, lo0, ft0);
  placeAt(c, s + half, la1, lo1, ft1);
  float east = float(eastNm(la0, lo0, lo1)), north = float(northNm(la0, la1));
  st.track = approach::bearingOf(east, north);
  st.knots = hypotf(east, north) / c.spanS * 3600;
  st.fpm = (ft1 - ft0) / c.spanS * 60;
  st.turnRate = c.turning ? remainderf(trackOver(c, s, s + half) - trackOver(c, s - half, s), 360) / half : 0;
  return st;
}
// The store's ground at a point, feet, read at once; and the top of the tallest obstacle within 0.1 NM.
float groundFt(double latitude, double longitude) {
  bool exact = true;
  float m = terrain::groundAt(latitude, longitude, exact);
  if (!exact) m = terrain::groundAt(latitude, longitude, exact);
  return m / .3048f;
}
float obstacleTopFt(double latitude, double longitude) {
  float top = NAN;
  if (const terrain::Obstacles* set = terrain::obstacleSet)
    for (unsigned i = 0; i < set->count; i++) {
      const terrain::Obstacle& o = set->data[i];
      if (fabs(o.latitude - latitude) > .002) continue;
      if (hypot(northNm(latitude, o.latitude), eastNm(latitude, longitude, o.longitude)) > .1) continue;
      float t = o.top & 0x7fff;
      if (!(top >= t)) top = t;
    }
  return top;
}
float nmToSite(const AccidentCase& c, double latitude, double longitude) {
  return float(hypot(northNm(latitude, c.siteLatitude), eastNm(latitude, longitude, c.siteLongitude)));
}
// What is in the way at a point: the ground, an obstacle the store holds, and at the site what was hit.
float inTheWayFt(const AccidentCase& c, double latitude, double longitude) {
  float ft = groundFt(latitude, longitude), mast = obstacleTopFt(latitude, longitude);
  if (nmToSite(c, latitude, longitude) < .1f) {
    ft += c.aboveFt;
    if (isfinite(c.siteFt)) ft = fmaxf(ft, c.siteFt + c.aboveFt);
  }
  return mast > ft ? mast : ft;
}
// Section 6.2's recovery from a state: a second's delay, then `g` more to a 6 degree climb, straight on at
// the speed then, until a mile past the site (and no less than half a minute). The least clearance over
// what is in the way, and the clearance where it passes the site.
struct Recovery {
  float leastFt = INFINITY, atSiteFt = NAN, leastNm = NAN;
};
Recovery recover(const AccidentCase& c, const State& from, float g, double hitLatitude, double hitLongitude) {
  Recovery r;
  double latitude = from.latitude, longitude = from.longitude;
  float altitudeFt = from.altitudeFt, fpm = from.fpm, t = from.track * 0.0174533f;
  float climbFpm = from.knots * 101.27f * tanf(6 * 0.0174533f), nearest = INFINITY, gone = 0;
  const float dt = .25f;
  for (float s = 0; s < 150; s += dt) {
    if (s >= 1 && fpm < climbFpm) fpm = fminf(climbFpm, fpm + g * 32.174f * 60 * dt);
    altitudeFt += fpm * dt / 60;
    float nm = from.knots * dt / 3600;
    gone += nm;
    latitude += nm * cosf(t) / 60;
    longitude += nm * sinf(t) / (60 * cos(latitude * 0.017453292519943295));
    float clear = altitudeFt - inTheWayFt(c, latitude, longitude),
          site = float(hypot(northNm(latitude, hitLatitude), eastNm(latitude, longitude, hitLongitude)));
    if (clear < r.leastFt) r.leastFt = clear, r.leastNm = gone;
    if (site < nearest) nearest = site, r.atSiteFt = altitudeFt - inTheWayFt(c, hitLatitude, hitLongitude);
    if (s >= 30 && site > nearest + 1) break;
  }
  return r;
}

struct Result {
  float cautionS = NAN, warningS = NAN, tooLowS = NAN;  // Seconds before the impact each first came.
  Recovery quarter, one;
  bool flown = false;
};
Result fly(const AccidentCase& c, uint32_t& now) {
  using namespace clearance;
  Result r;
  airGroundState.state = AirGround::Airborne;
  terrain::phasing = terrain::Phasing{};
  terrain::warning = terrain::alerted = false;
  // The impact: the first second the record, carried on, is no higher than what was in the way, or else
  // its nearest to the site. No more than 45 s past the last point on record.
  float first = c.points.front().s + c.spanS / 2, last = c.points.back().s, impact = NAN, nearest = INFINITY, nearestS = last;
  {
    // The first look sets up the memory the store is read into, and fills the windows.
    State st = stateAt(c, first);
    for (int k = 0; k < 2; k++) terrainAhead(flying(st.latitude, st.longitude, st.altitudeFt, st.track, st.knots, st.fpm), now += 1000);
  }
  for (float s = first; s <= last + 45; s += .5f) {
    double latitude, longitude;
    float altitudeFt;
    accident::placeAt(c, s, latitude, longitude, altitudeFt);
    float site = nmToSite(c, latitude, longitude);
    if (site < nearest) nearest = site, nearestS = s;
    if (s > last - 60 && altitudeFt <= inTheWayFt(c, latitude, longitude)) {
      impact = s;
      break;
    }
    if (site > nearest + .3f) break;
  }
  bool met = isfinite(impact);
  if (!met) impact = nearestS;
  printf("\n%s  %s\n", c.number, c.what);
  if (c.constructed) printf("  constructed: %s\n", c.constructed);
  // What was hit: where the record meets the store's ground, else the site the NTSB gives.
  double hitLatitude = c.siteLatitude, hitLongitude = c.siteLongitude;
  {
    double latitude, longitude;
    float altitudeFt;
    accident::placeAt(c, impact, latitude, longitude, altitudeFt);
    if (met) hitLatitude = latitude, hitLongitude = longitude;
    printf("  the record %s %.1f s after its last point, %.2f NM from the site the NTSB gives, at %.0f ft; the store's "
           "ground there %.0f ft, at the site %.0f ft (the NTSB: %.0f ft)\n",
           met ? "meets the ground" : "passes nearest the site", impact - last, nmToSite(c, latitude, longitude), altitudeFt,
           groundFt(latitude, longitude), groundFt(c.siteLatitude, c.siteLongitude), c.siteFt);
  }
  State cautionAt{}, warningAt{};
  int unknown = 0, looks = 0;
  bool tooLow = false;
  for (float s = first; s <= impact; s += 1) {
    State st = stateAt(c, s);
    Shown sh = flying(st.latitude, st.longitude, st.altitudeFt, st.track, st.knots, st.fpm);
    sh.turn = c.turning;
    sh.turnRate = st.turnRate;
    terrain::Ahead a = terrainAhead(sh, now += 1000);
    looks++;
    unknown += !a.known;
    bool caution = a.cautionS <= 40 || a.imminentS <= 60, warning = a.warningS <= 20 || a.imminentS <= 40;
    // The premature descent alert, as PanelAlerts::updatePremature judges it.
    float height = st.altitudeFt - groundFt(st.latitude, st.longitude), over = st.altitudeFt - a.runwayFt;
    if (a.runwayNm <= trafficNm && isfinite(over) && !(height <= over)) height = over;
    float floor = a.arriving ? prematureFloorFt(a.runwayNm) : NAN, sink = -st.fpm;
    bool low = isfinite(floor) && (tooLow ? height - prematureLossFt(sink) < floor + prematureClearFt
                                          : height - prematureLossFt(sink) < floor && sink > -300);
    tooLow = low;
    auto said = [&](const char* text, float& at, State* keep) {
      if (isfinite(at)) return;
      at = impact - s;
      if (keep) *keep = st;
      printf("  %-8s %5.1f s and %4.2f NM before: %.5f, %.5f at %.0f ft, %.0f kt on %03.0f true, %+.0f fpm, %.0f ft over the "
             "ground; %s%s\n",
             text, at, st.knots * at / 3600, st.latitude, st.longitude, st.altitudeFt, st.knots, st.track, st.fpm,
             st.altitudeFt - groundFt(st.latitude, st.longitude), phaseName(a.phase), a.obstacle ? ", an obstacle" : "");
    };
    if (low) said("TOO LOW", r.tooLowS, nullptr);
    if (caution || warning) said("TERRAIN", r.cautionS, &cautionAt);
    if (warning) said("PULL UP", r.warningS, &warningAt);
    terrain::alerted = caution || warning;
    terrain::warning = warning;
  }
  terrain::warning = terrain::alerted = false;
  r.flown = unknown == 0;
  if (unknown) printf("  %d of %d looks were not all in memory\n", unknown, looks);
  if (isfinite(r.warningS)) {
    r.quarter = recover(c, warningAt, .25f, hitLatitude, hitLongitude);
    r.one = recover(c, warningAt, 1, hitLatitude, hitLongitude);
    printf("  from PULL UP, 1 s then 0.25 g to 6 degrees: clears what was hit by %+.0f ft, the least clearance %+.0f ft "
           "%.2f NM on; with 1 g: %+.0f ft and %+.0f ft\n",
           r.quarter.atSiteFt, r.quarter.leastFt, r.quarter.leastNm, r.one.atSiteFt, r.one.leastFt);
  } else if (isfinite(r.cautionS)) {
    r.quarter = recover(c, cautionAt, .25f, hitLatitude, hitLongitude);
    r.one = recover(c, cautionAt, 1, hitLatitude, hitLongitude);
    printf("  no PULL UP. From TERRAIN, 1 s then 0.25 g to 6 degrees: clears what was hit by %+.0f ft, the least "
           "clearance %+.0f ft; with 1 g: %+.0f ft and %+.0f ft\n",
           r.quarter.atSiteFt, r.quarter.leastFt, r.one.atSiteFt, r.one.leastFt);
  } else {
    printf("  no terrain alert before the impact\n");
  }
  return r;
}
}  // namespace accident

std::vector<AccidentCase> accidentCasesList() {
  std::vector<AccidentCase> all;
  auto record = [](const AccidentPoint* p, size_t n) { return std::vector<AccidentPoint>(p, p + n); };
#define RECORD(a) record(a, sizeof(a) / sizeof(a[0]))
  // Apache Junction, Arizona, 23 November 2011: a Rockwell 690A level at 4,500 ft into Superstition Mountain
  // at night, 190 kt. The radar's points are plotted in the docket, not listed.
  for (float track : {105.f, 100.f, 110.f}) {
    static char what[3][96];
    static int n = 0;
    snprintf(what[n], sizeof(what[n]), "Rockwell 690A, Superstition Mountain: level at night at 190 kt, on %03.0f true", track);
    all.push_back({"WPR12MA046", what[n++], straightInto(33.43940, -111.45092, track, 190, 0, 4500, 150), 33.43940,
                   -111.45092, 4500, 0, 6, false,
                   "a straight line to the site, level at 4,500 ft at 190 kt for 2.5 minutes, as the NTSB's performance "
                   "study has it; the 105 true is read off its route figure, so 100 and 110 are flown as well"});
  }
  // Mount Potosi, Nevada, 8 November 2007: a Cessna T182T climbing out of North Las Vegas at night into
  // rising ground. The radar table in the docket is a scan; the report's own averages are used.
  all.push_back({"SEA08FA023", "Cessna T182T, Mount Potosi: a night climb into rising ground",
                 straightInto(35.95903, -115.49390, 220, 100, 406, 7200, 360), 35.95903, -115.49390, 7200, 0, 6, false,
                 "a straight line to the site over the last 6 minutes at the report's averages, 100 kt and a climb of 406 "
                 "fpm, ending at the 7,200 ft of the site; the 220 true is the track of the scanned radar table's last "
                 "returns (the report gives a heading of 222)"});
  // Altadena, California, 15 May 2016: a Cessna R182 level at 4,000 ft in cloud on a vector, into the San
  // Gabriel Mountains. The report's coordinates lie 0.4 NM off the radar's track, where the store's ground is
  // 3,373 ft; its words put the site at about 4,000 ft near the last radar return, and that is where the
  // radar's track meets the store's ground.
  all.push_back({"WPR16FA111", "Cessna R182, Brown Mountain: level in cloud on a vector, as the radar had it", RECORD(altadena),
                 34.224723, -118.139442, 4000, 0, 20, false, nullptr});
  // Billings, Montana, 11 January 2020: a Cessna TR182 level at night into the guy wire of a 185 ft tower on
  // a 4,744 ft hill. The NTSB gives the wreckage, 1,450 ft on from the tower along 295 degrees.
  {
    double latitude = 46.232498 - 1450 / 6076.1 * cos(295 * 0.017453292519943295) / 60,
           longitude = -108.36555 - 1450 / 6076.1 * sin(295 * 0.017453292519943295) / (60 * cos(46.2325 * 0.017453292519943295));
    all.push_back({"WPR20FA063", "Cessna TR182, Billings: level at night into a 185 ft tower on a hill", RECORD(billings),
                   latitude, longitude, 4744, 185, 6, false,
                   "the flight is the aircraft's own record; the tower's place is worked out from the wreckage's, 1,450 ft "
                   "back along the 295 degrees the NTSB gives, and the whole 185 ft of it is to be cleared"});
  }
  // Steamboat Springs, Colorado, 10 December 2021: a Piper PA-46-500TP on the RNAV (GPS)-E at night in
  // cloud, below each step-down, then a left turn into Emerald Mountain.
  all.push_back({"CEN22FA069", "Piper PA-46, Emerald Mountain: below the approach's steps, then a turn into the mountain",
                 RECORD(steamboat), 40.459893, -106.85728, 8172, 0, 6, true, nullptr});
  // Raleigh, North Carolina, 20 October 2019: a Piper PA-32 on a night visual approach to runway 32 into
  // 100 ft pines, 1.2 miles short. The NTSB's site is an estimate and it gives no elevation.
  all.push_back({"ERA20FA014", "Piper PA-32, Raleigh: a night descent into 100 ft trees short of the runway",
                 RECORD(raleigh), 35.854167, -78.757667, NAN, 100, 20, false, nullptr,
                 "the trees are not in the store, and 150 ft over the ground a mile from the threshold is above the "
                 "premature descent alert's line there (53 ft over the runway)"});
  // Stuart, Virginia, 24 October 2004: a Beech King Air 200 on the localizer approach to Martinsville five
  // miles displaced, then a straight-ahead missed approach into Bull Mountain.
  all.push_back({"IAD05MA006", "Beech King Air 200, Bull Mountain: a missed approach begun late, straight ahead",
                 RECORD(stuart), 36.70613, -80.19212, 2400, 0, 24, false, nullptr});
#undef RECORD
  return all;
}

// Each case that the function covers must give PULL UP at least 10 s before the impact, with every look in
// memory, and section 6.2's recovery from it, at a quarter g, must clear what was hit. Whether it also
// clears everything for a mile past is printed and counted, not required: the standard's test is the
// terrain of the accident. A case marked `beyond` is flown and printed, and nothing is asked of it.
void accidentCases() {
  uint32_t now = 900000;
  puts("\nTSO-C151c Appendix 3 section 6: accident cases, flown again from the NTSB's data");
  std::vector<AccidentCase> all = accidentCasesList();
  int warned = 0, cleared = 0, clearedAll = 0, asked = 0;
  for (const AccidentCase& c : all) {
    accident::Result r = accident::fly(c, now);
    if (c.beyond) {
      printf("  not asked of the function: %s\n", c.beyond);
      continue;
    }
    asked++;
    bool ok = r.flown && r.warningS >= 10 && r.quarter.atSiteFt > 0;
    warned += r.warningS >= 10;
    cleared += r.quarter.atSiteFt > 0;
    clearedAll += r.quarter.leastFt > 0;
    printf("%s %s: PULL UP %.0f s before, the recovery clears what was hit by %+.0f ft%s\n", ok ? "ok  " : "FAIL", c.number,
           r.warningS, r.quarter.atSiteFt, r.quarter.leastFt > 0 ? "" : ", and not the higher ground past it");
    if (!ok) failures++;
  }
  printf("\naccident cases: %d runs asked of the function, %d warned at least 10 s before, %d recoveries clear what was "
         "hit, %d of them everything for a mile past; %d more flown outside what it covers\n",
         asked, warned, cleared, clearedAll, int(all.size()) - asked);
}
