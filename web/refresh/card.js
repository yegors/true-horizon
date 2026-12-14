// The two pictures drawn from the showcase's own, each a page in this folder (needs Playwright):
//   card.html  the link preview X, iMessage, Slack and the like show for the showcase   web/site/og.jpg, 1200 x 630
//   hero.html  the picture at the head of the README                                    docs/screens/hero.jpg, 2400 x 1290
// node web/refresh/card.js   after a change to either page, or to the pictures they show (web/site/img).
// CHROME names a browser to use when Playwright's own is not installed.
const path = require("path");
const { chromium } = require("playwright");
const pictures = [
  ["card.html", path.join("..", "site", "og.jpg"), 1200, 630, 88],
  ["hero.html", path.join("..", "..", "docs", "screens", "hero.jpg"), 2400, 1290, 90],
];
(async () => {
  const args = process.platform === "win32"
    ? ["--disable-features=AutofillAiWalletPrivatePasses,AutofillAmbientAutofill"]
    : [];
  const browser = await chromium.launch({ args, executablePath: process.env.CHROME });
  for (const [page, out, width, height, quality] of pictures) {
    const tab = await browser.newPage({ viewport: { width, height } });
    await tab.goto("file://" + path.join(__dirname, page), { waitUntil: "networkidle" });
    await tab.screenshot({ path: path.join(__dirname, out), type: "jpeg", quality });
    await tab.close();
    console.log("drew", path.normalize(path.join("web", "refresh", out)));
  }
  await browser.close();
})();
