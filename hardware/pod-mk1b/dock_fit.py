"""Receiver clearances in mm, per side along X and behind the rail."""

# The 0.10 mm slot gripped over 45 mm. The 0.18 mm sample rocked.
FITS = {"A": .03, "B": .14, "C": .18}
PLAY = FITS["B"]
RECEIVER_PLATE = f"Fit-B-{PLAY:.2f}mm-receiver.3mf"
