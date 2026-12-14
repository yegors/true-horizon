// Data link weather (SiriusXM through the GDL 69A SXM; FIS-B selectable on the weather page): a
// simulated weather situation over the Pacific Northwest (a Pacific cold front with its rain shield,
// embedded and post-frontal cells, mountain effects) cut into the XM products, broadcast on their
// real cadence; METARs and TAFs that agree with the sim's own wind, temperature and pressure; the map
// painter that draws the products on every map; and the Map – Weather Data Link page.
//
//   sys.ext.weather            WeatherApi (metar, taf, windsAloft, status)
//   sys.ext.wxLinkFail(on)     fail / restore the data link (products then age out)
//   nxi.state().weather        service, products and their ages
import type { App } from "../app";
import type { MfdPage } from "../mfd/mfd";
import type { WeatherApi } from "../sys/contracts";
import { addPainter } from "../map/renderer";
import { WxModel, seasonalIsaDev } from "./wxModel";
import { WxProducts, SCHED } from "./wxProducts";
import type { GduEvent } from "../gdu/events";
import { setupOf } from "../map/setup";
import { WxPainter, ageText, legendSections, wxHooks } from "./wxDraw";
import { WeatherPage, drawLegendWindow } from "./wxPage";
import { wxInfo } from "./wxInfo";
import { HAZ } from "./config";
import { ConnextWx } from "./connext";

const PRODUCT_NAMES: [string, string][] = [
  ["nexrad", "NEXRAD"], ["nexradCN", "NEXRAD (CN)"], ["echoTops", "Echo Tops"], ["cloudTops", "Cloud Tops"], ["lightning", "Lightning"],
  ["cellMov", "Cell Movement"], ["sigmet", "SIGMET"], ["airmet", "AIRMET"], ["metar", "METAR"], ["taf", "TAF"], ["city", "City Forecast"],
  ["sfc", "Surface Analysis"], ["frzLvl", "Freezing Level"], ["winds", "Winds Aloft"], ["county", "County Warnings"], ["cyclone", "Cyclone"],
  ["icing", "Icing"], ["turb", "Turbulence"], ["pirep", "PIREP"], ["airep", "AIREP"], ["tfr", "TFR"],
];

export function installWeather(app: App): { page: MfdPage | null } {
  const s = app.sys;
  // The day's temperature: the sim's atmosphere starts at the season's ISA deviation for the date and
  // hour over Puget Sound (a December evening is about 7 °C at sea level, not ISA's 15), so the OAT,
  // density altitude, METARs, winds-aloft temperatures and freezing level agree with the calendar.
  // A scenario takes the new hour's value unless the instructor has set the deviation by hand.
  let seasonal = seasonalIsaDev(s.time.utc ?? new Date(app.startUtc));
  s.sim.set("WIsaDev", seasonal);
  const prevSeason = s.ext.onScenario;
  s.ext.onScenario = () => {
    prevSeason?.();
    if (s.sim.control("WIsaDev") === seasonal) s.sim.set("WIsaDev", (seasonal = seasonalIsaDev(s.time.utc ?? new Date(app.startUtc))));
  };
  if (!HAZ.weather) return { page: null };
  const model = new WxModel(s, app.startUtc / 1000);
  const products = new WxProducts(s, model);
  products.source = HAZ.weather === "cnxt" ? "CNXT" : HAZ.weather === "fisb" ? "FISB" : "XM";
  if (HAZ.connext) {
    const c = new ConnextWx(app);
    products.cnxt = c;
    app.updaters.push((dt) => c.update(dt));
    (s.ext as any).connextWx = c;
    (s.ext as any).connextFail = (f: any) => (c.failure = f ?? null);
  }

  // A scenario that sets the clock starts the weather again from the new time.
  app.afterStep.push(() => {
    const e = app.startUtc / 1000;
    if (e !== model.epoch) {
      model.setEpoch(e);
      products.reset();
    }
  });

  const api: WeatherApi = {
    metar(ident) {
      const r = products.metarOf(ident);
      if (!r) return null;
      return { raw: r.raw, flightCategory: r.cat, ageMin: Math.max(0, Math.round((products.now() - r.obs) / 60)) };
    },
    taf(ident) {
      const raw = products.tafOf(ident);
      return raw ? { raw } : null;
    },
    windsAloft(lat, lon, ft) {
      return model.windAt(lat, lon, ft, products.now());
    },
    status() {
      const ok = s.power.avionics && products.failAt === null;
      return {
        service: "SiriusXM Aviator Pro",
        signal: ok ? 3 : 0,
        products: PRODUCT_NAMES.map(([k, name]) => {
          const st = products.state(k);
          return { name, ageMin: st.age === null || st.expired ? null : Math.floor(st.age / 60) };
        }),
      };
    },
  };
  s.ext.weather = api;
  (s.ext as any).wxProducts = products;
  (s.ext as any).wxLinkFail = (on: boolean) => {
    products.failAt = on ? products.now() : null;
  };

  const prevScen = s.ext.onScenario;
  s.ext.onScenario = () => {
    prevScen?.();
    products.coldStarted = false;
    products.failAt = null;
    if (products.cnxt) Object.assign(products.cnxt, { last: null, phase: "idle", status: [], nextAutoUtc: null, retryUtc: null, inhibited: false, autoFails: 0, failure: null });
  };

  addPainter(s, new WxPainter(products));

  // The Information window (from any MFD map).
  app.mfd.popups.push({ active: () => wxInfo.active(), draw: (ctx, now) => wxInfo.draw(ctx, now), handle: (ev) => wxInfo.handle(ev) });

  const page = new WeatherPage(app, products);
  app.updaters.push((dt) => page.regWin?.update(dt));

  // The Navigation Map's weather legends (Map Opt > Legend, PG p262-263): the legends of the weather
  // products on that map; the Legend softkey again, the FMS knob push or CLR removes the window, the
  // FMS knob scrolls it.
  const nav = { open: false, scroll: 0, h: 0 };
  const onNavMap = () => app.mfd.current.group === "Map" && app.mfd.current.name === "Navigation Map";
  const navLayers = () => {
    const m = s.settings.mfdMap;
    const xm = products.source === "XM";
    return { nexrad: m.nexrad, lightning: m.lightning && products.source !== "FISB", metar: m.metar, cellMov: xm && m.nexrad && setupOf(m).on.wxCellMov !== false };
  };
  s.ext.openWeatherLegend = () => {
    nav.open = !nav.open;
    nav.scroll = 0;
  };
  s.ext.weatherLegendOpen = () => nav.open && onNavMap();
  app.mfd.popups.push({
    active: () => {
      if (nav.open && !onNavMap()) nav.open = false;
      return nav.open;
    },
    draw: (ctx) => {
      nav.h = drawLegendWindow(ctx, legendSections(navLayers(), setupOf(s.settings.mfdMap).nexradRegion, products.source), nav.scroll);
    },
    handle: (ev) => {
      if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
        nav.scroll = Math.max(0, Math.min(Math.max(0, nav.h - 600), nav.scroll + Math.sign(ev.delta) * 40));
        return true;
      }
      if (ev.kind === "key" && (ev.key === "FMS_PUSH" || ev.key === "CLR")) {
        nav.open = false;
        return true;
      }
      return false;
    },
  });

  // ENT on a METAR flag: WPT - Weather Information for the airport, its METAR and TAF scrolled with the
  // FMS knob or ENT; the FMS knob push or CLR goes back to the map (PG p289).
  let wxReturn = false;
  let wrapped: any = null;
  wxHooks.openAirportWx = (ident: string) => {
    const a = s.db.airport(ident);
    const apt = app.mfd.find("WPT", "Airport Information") as any;
    if (!a || !apt?.setAirport || !apt.setView) return false;
    const from = app.mfd.current;
    app.mfd.show(apt);
    apt.setAirport(a);
    apt.setView("wx");
    apt.goBack = from;
    apt.cursor?.goto?.("wx");
    wxReturn = true;
    if (wrapped !== apt) {
      wrapped = apt;
      const orig = apt.handle.bind(apt);
      apt.handle = (ev: GduEvent) => {
        if (wxReturn && (apt.view !== "wx" || app.mfd.current !== apt)) wxReturn = false;
        if (wxReturn && ev.kind === "key") {
          if (ev.key === "FMS_PUSH" || ev.key === "CLR") {
            wxReturn = false;
            apt.cursor?.deactivate?.();
            apt.doGoBack();
            return true;
          }
          if (ev.key === "ENT") {
            apt.wxFirst = (apt.wxFirst ?? 0) + 1;
            return true;
          }
        }
        return orig(ev);
      };
    }
    return true;
  };

  const prev = s.ext.stateExtras;
  s.ext.stateExtras = () => ({
    ...(prev?.() ?? {}),
    connext: products.cnxt ? { phase: products.cnxt.phase, status: products.cnxt.statusLines(), signal: products.cnxt.signal(), registered: products.cnxt.registered, delivered: products.cnxt.last?.utc ?? null, rate: products.cnxt.updateRate, inhibited: products.cnxt.inhibited, bytes: [Math.round(products.cnxt.bytesDone), products.cnxt.bytesTotal] } : null,
    weather: {
      source: page.source,
      linkFailed: products.failAt !== null,
      layers: page.L,
      products: Object.fromEntries(Object.keys(SCHED).map((k) => {
        const st = products.state(k);
        return [k, ageText(st.age, st.expired)];
      })),
    },
  });
  return { page };
}
