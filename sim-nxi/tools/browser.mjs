import { chromium } from "playwright";

// Windows account lockouts with fresh profiles (Chromium issue 541310282).
export function launch() {
  const args = process.platform === "win32"
    ? ["--disable-features=AutofillAiWalletPrivatePasses,AutofillAmbientAutofill"]
    : [];
  return chromium.launch({ args });
}
