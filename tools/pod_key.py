"""Create the ignored pod key once. Never display or replace an existing key."""

from pathlib import Path
import secrets

HEADER = Path(__file__).resolve().parents[1] / "firmware/libraries/PodLink/src/PodLinkSecret.h"

if __name__ == "__main__":
    try:
        with HEADER.open("x", encoding="ascii") as header:
            header.write("#pragma once\nnamespace PodLink {\n"
                         f'constexpr char networkKey[] = "{secrets.token_hex(20)}";\n'
                         "}\n")
    except FileExistsError:
        raise SystemExit("PodLinkSecret.h already exists. Kept the existing key.")
    print("Created PodLinkSecret.h. Keep it private and use the same key for both boards.")
