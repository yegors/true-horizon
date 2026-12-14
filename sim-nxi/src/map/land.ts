// Land data for the map's Land group: cities by size, the names of the large waters, and the state
// and national borders of the region. The terrain region gives the water itself; these are the
// labels and lines the basemap database adds. Public geography of the Pacific Northwest.
export interface City {
  name: string;
  lat: number;
  lon: number;
  size: "large" | "medium" | "small";
}
export const CITIES: City[] = [
  { name: "SEATTLE", lat: 47.6062, lon: -122.3321, size: "large" },
  { name: "PORTLAND", lat: 45.5152, lon: -122.6784, size: "large" },
  { name: "VANCOUVER", lat: 49.2827, lon: -123.1207, size: "large" },
  { name: "TACOMA", lat: 47.2529, lon: -122.4443, size: "medium" },
  { name: "SPOKANE", lat: 47.6588, lon: -117.426, size: "medium" },
  { name: "BELLEVUE", lat: 47.6101, lon: -122.2015, size: "medium" },
  { name: "EVERETT", lat: 47.979, lon: -122.2021, size: "medium" },
  { name: "KENT", lat: 47.3809, lon: -122.2348, size: "medium" },
  { name: "RENTON", lat: 47.4829, lon: -122.2171, size: "medium" },
  { name: "FEDERAL WAY", lat: 47.3223, lon: -122.3126, size: "medium" },
  { name: "YAKIMA", lat: 46.6021, lon: -120.5059, size: "medium" },
  { name: "BELLINGHAM", lat: 48.7519, lon: -122.4787, size: "medium" },
  { name: "KENNEWICK", lat: 46.2112, lon: -119.1372, size: "medium" },
  { name: "SALEM", lat: 44.9429, lon: -123.0351, size: "medium" },
  { name: "VICTORIA", lat: 48.4284, lon: -123.3656, size: "medium" },
  { name: "AUBURN", lat: 47.3073, lon: -122.2285, size: "medium" },
  { name: "REDMOND", lat: 47.674, lon: -122.1215, size: "medium" },
  { name: "KIRKLAND", lat: 47.6769, lon: -122.206, size: "medium" },
  { name: "OLYMPIA", lat: 47.0379, lon: -122.9007, size: "medium" },
  { name: "LAKEWOOD", lat: 47.1718, lon: -122.5185, size: "medium" },
  { name: "PUYALLUP", lat: 47.1854, lon: -122.2929, size: "small" },
  { name: "BREMERTON", lat: 47.5673, lon: -122.6326, size: "small" },
  { name: "MARYSVILLE", lat: 48.0518, lon: -122.1771, size: "small" },
  { name: "LYNNWOOD", lat: 47.8209, lon: -122.3151, size: "small" },
  { name: "ISSAQUAH", lat: 47.5301, lon: -122.0326, size: "small" },
  { name: "MONROE", lat: 47.8554, lon: -121.9709, size: "small" },
  { name: "ENUMCLAW", lat: 47.2043, lon: -121.9915, size: "small" },
  { name: "NORTH BEND", lat: 47.4957, lon: -121.7868, size: "small" },
  { name: "SNOQUALMIE", lat: 47.5287, lon: -121.8254, size: "small" },
  { name: "ARLINGTON", lat: 48.1987, lon: -122.1251, size: "small" },
  { name: "MOUNT VERNON", lat: 48.4201, lon: -122.3375, size: "small" },
  { name: "ANACORTES", lat: 48.5126, lon: -122.6127, size: "small" },
  { name: "OAK HARBOR", lat: 48.2932, lon: -122.6432, size: "small" },
  { name: "PORT ANGELES", lat: 48.1181, lon: -123.4307, size: "small" },
  { name: "PORT TOWNSEND", lat: 48.117, lon: -122.7604, size: "small" },
  { name: "SHELTON", lat: 47.2151, lon: -123.1007, size: "small" },
  { name: "CENTRALIA", lat: 46.7162, lon: -122.9543, size: "small" },
  { name: "CHEHALIS", lat: 46.662, lon: -122.9646, size: "small" },
  { name: "ABERDEEN", lat: 46.9754, lon: -123.8157, size: "small" },
  { name: "ELLENSBURG", lat: 46.9965, lon: -120.5478, size: "small" },
  { name: "WENATCHEE", lat: 47.4235, lon: -120.3103, size: "small" },
  { name: "LONGVIEW", lat: 46.1382, lon: -122.9382, size: "small" },
  { name: "SILVERDALE", lat: 47.6445, lon: -122.6946, size: "small" },
  { name: "GIG HARBOR", lat: 47.3293, lon: -122.5801, size: "small" },
  { name: "BAINBRIDGE IS", lat: 47.6262, lon: -122.5212, size: "small" },
  { name: "EATONVILLE", lat: 46.8673, lon: -122.2654, size: "small" },
  { name: "PACKWOOD", lat: 46.6079, lon: -121.6712, size: "small" },
  { name: "CLE ELUM", lat: 47.1954, lon: -120.9392, size: "small" },
  { name: "SEQUIM", lat: 48.0795, lon: -123.1018, size: "small" },
  { name: "BURLINGTON", lat: 48.4757, lon: -122.3254, size: "small" },
  { name: "SNOHOMISH", lat: 47.913, lon: -122.0982, size: "small" },
  { name: "BOTHELL", lat: 47.7623, lon: -122.2054, size: "small" },
  { name: "TUKWILA", lat: 47.4740, lon: -122.2610, size: "small" },
  { name: "BURIEN", lat: 47.4704, lon: -122.3468, size: "small" },
];

// Names of waters, drawn in blue, and the range class (like a city) they belong to.
export const WATERS: { name: string; lat: number; lon: number; big: boolean }[] = [
  { name: "PUGET SOUND", lat: 47.72, lon: -122.44, big: true },
  { name: "LAKE WASHINGTON", lat: 47.6, lon: -122.255, big: false },
  { name: "LAKE SAMMAMISH", lat: 47.59, lon: -122.095, big: false },
  { name: "HOOD CANAL", lat: 47.62, lon: -122.94, big: false },
  { name: "STRAIT OF JUAN DE FUCA", lat: 48.25, lon: -123.6, big: true },
  { name: "SAN JUAN ISLANDS", lat: 48.56, lon: -123.0, big: true },
  { name: "COLUMBIA RIVER", lat: 46.12, lon: -123.35, big: true },
  { name: "LAKE CHELAN", lat: 48.0, lon: -120.4, big: false },
  { name: "ALDER LAKE", lat: 46.8, lon: -122.31, big: false },
  { name: "LAKE TAPPS", lat: 47.235, lon: -122.17, big: false },
  { name: "AMERICAN LAKE", lat: 47.13, lon: -122.56, big: false },
  { name: "RIFFE LAKE", lat: 46.52, lon: -122.3, big: false },
  { name: "LAKE CUSHMAN", lat: 47.48, lon: -123.25, big: false },
  { name: "SKAGIT BAY", lat: 48.31, lon: -122.5, big: false },
  { name: "POSSESSION SOUND", lat: 47.96, lon: -122.29, big: false },
  { name: "PACIFIC OCEAN", lat: 47.0, lon: -124.9, big: true },
  { name: "LAKE UNION", lat: 47.64, lon: -122.333, big: false },
  { name: "KEECHELUS LAKE", lat: 47.36, lon: -121.36, big: false },
  { name: "BANKS LAKE", lat: 47.75, lon: -119.25, big: false },
];

// State and national borders, as lat/lon polylines.
export const BORDERS: [number, number][][] = [
  // Canada: the 49th parallel east of Boundary Bay.
  [[49.0, -123.04], [49.0, -122.0], [49.0, -121.0], [49.0, -120.0], [49.0, -119.0], [49.0, -118.0], [49.0, -117.04], [49.0, -116.0]],
  // Washington / Idaho.
  [[49.0, -117.04], [48.0, -117.04], [47.0, -117.04], [46.43, -117.04], [46.0, -116.92]],
  // Washington / Oregon east of the Columbia's bend.
  [[46.0, -116.92], [46.0, -118.0], [46.0, -118.98]],
];
