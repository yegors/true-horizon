"""Composite camera-tracked type over the Cycles sequence with FFmpeg and libass.

python hardware/pod-mk1b/film.py .build/mk1b-showcase [--proof]
The proof uses four key poses. Production frames include the full camera move.
"""
import json
from pathlib import Path
import subprocess
import sys

FPS = 24
HOLD = {0: 16, 72: 48, 125: 43, 160: 61, 228: 123}
# A name, its role, then an anchor in the 1600 x 1000 film frame.
LABELS = {
    72: [
        ("pack", "3000 mAh", "3.7 V battery", 210, 351),
        ("pin", "4 mm pin", "Slide lock", 213, 858),
        ("probe", "Pitot probe", "Total pressure", 1345, 432),
    ],
    125: [
        ("static", "Flush port", "Static pressure", 333, 103),
        ("hose", "Shared air lines", "Two airspeed sensors", 1304, 793),
    ],
    160: [
        ("watchdog", "STWD100", "Watchdog", 459, 104),
        ("boost", "MiniBoost", "5 V for Holybro", 951, 104),
        ("controller", "ESP32-S3", "Controller", 286, 894),
        ("switch", "TPS22918", "Laser power switch", 716, 894),
    ],
    228: [
        ("Range", "LR1200E2", "Laser distance", 242, 128),
        ("Climate", "SHT41", "Temperature & humidity", 614, 128),
        ("Static", "BMP585", "Static pressure", 986, 128),
        ("Secondary", "SDP33", "Low-speed comparison", 1358, 128),
        ("Current", "INA228", "Voltage & current", 235, 872),
        ("Motion", "ICM-45686", "Gyro & accelerometer", 612, 872),
        ("Primary", "MS5525DSO", "Primary airspeed", 988, 872),
        ("Compass", "RM3100", "Magnetic heading", 1365, 872),
    ],
}
# Advanced SubStation Alpha uses BGR. All graphics snap to the same frame clock.
ICE, ORANGE, WHITE = "FFDB9C", "5494FF", "FFFDFC"
HEADER = """[Script Info]
ScriptType: v4.00+
PlayResX: 1600
PlayResY: 1000
ScaledBorderAndShadow: yes
WrapStyle: 2
[V4+ Styles]
Format: Name,Fontname,Fontsize,PrimaryColour,SecondaryColour,OutlineColour,BackColour,Bold,Italic,Underline,StrikeOut,ScaleX,ScaleY,Spacing,Angle,BorderStyle,Outline,Shadow,Alignment,MarginL,MarginR,MarginV,Encoding
Style: Type,Arial,40,&H00FFFFFF,&H00FFFFFF,&H90100905,&H70100905,-1,0,0,0,100,100,0,0,1,2,0,5,0,0,0,1
[Events]
Format: Layer,Start,End,Style,Name,MarginL,MarginR,MarginV,Effect,Text
"""


def stamp(t):
    n = round(100*t/FPS)
    return f"0:{n//6000:02}:{n//100%60:02}.{n%100:02}"


def graphics(path, frames, proof):
    events = [HEADER]
    for i,f in enumerate(frames):
        p = json.loads((path/f"{f:03}.json").read_text())
        def place(z, fmt, text):
            events.append(f"Dialogue: {z},{stamp(i)},{stamp(i+1)},Type,,0,0,0,,{{{fmt}}}{text}\n")

        def font(x,y,text,size,color,fade,bold=1,align=5,space=0):
            place(3,fr"\an{align}\pos({x},{y})\fs{size}\fsp{space}\b{bold}\c&H{color}&\alpha&H{fade}&\blur0.45",text)

        def shape(x,y,points,color,fade,layer=1):
            drawing = "m " + " l ".join(f"{a} {b}" for a,b in points)
            place(layer,fr"\an7\pos({x},{y})\p1\bord0\shad0\c&H{color}&\alpha&H{fade}&",drawing)

        def alpha(gain):
            return f"{round(255*(1-max(0,min(1,gain)))):02X}"

        if not proof and f < 34:
            fade = alpha((34-f)/13)
            for x in range(68,116,16):
                shape(x,831,[(0,33),(19,0),(28,0),(9,33)],ORANGE,fade)
            font(145,847,"TRUE HORIZON",26,ICE,fade,align=4,space=4)
            font(66,910,"MK1-B   /   WINDOW POD",58,WHITE,fade,align=4)
        for key,labels in LABELS.items():
            first = frames.index(key)
            last = first + (0 if proof else HOLD[key])
            if (proof and key != f) or not first-10 <= i <= last+6:
                continue
            for n,(point,title,sub,cx,cy) in enumerate(labels):
                age = 30 if proof else i-first+10-3*n
                fade = alpha(1 if proof else min(age/7,1 if key==228 else (last+6-i)/7))
                if fade == "FF":
                    continue
                x,y = map(round,p[point])
                # Stop before each board so its markings remain legible.
                up = cy < y
                if key == 228:
                    y += (-1 if up else 1)*dict(Range=94,Climate=68,Static=65,Secondary=125,
                        Current=77,Motion=148,Primary=74,Compass=48)[point]
                if key == 72 and point == "pack":
                    ex,ey = cx+123,cy
                else:
                    ex,ey = cx,cy+(55 if up else -55)
                s = min(1,age/8)
                endx,endy = round((ex-x)*s),round((ey-y)*s)
                thick = (0,2) if abs(endx)>abs(endy) else (2,0)
                dx,dy = thick
                shape(x,y,[(0,0),(endx,endy),(endx+dx,endy+dy),(dx,dy)],ICE,fade)
                shape(x-6,y-6,[(0,6),(6,0),(12,6),(6,12)],ORANGE,fade,2)
                # Back the type with translucent ink against the studio highlights.
                w = 167 if key == 228 else max(111,round(len(sub)*7.1+23),round(len(title)*10.5+22))
                shape(cx-w,cy-49,[(0,0),(2*w,0),(2*w,99),(0,99)],"190E07",alpha(.79*(1-int(fade,16)/255)),2)
                font(cx,cy-16,title,38,WHITE,fade)
                font(cx,cy+20,sub,27,ICE,fade,0)
        if not proof:
            length = round(1490*(i+1)/len(frames))
            shape(55,974,[(0,0),(length,0),(length,3),(0,3)],ORANGE,"22")
    (path/"callouts.ass").write_text("".join(events),encoding="utf8")


def main():
    proof = "--proof" in sys.argv
    path = Path(sys.argv[1]).resolve()/("proof" if proof else "film")
    frames = list(LABELS) if proof else [f for f in range(229) for _ in range(1+HOLD.get(f,0))]
    graphics(path,frames,proof)
    command = ["ffmpeg","-loglevel","error","-y","-f","image2pipe","-framerate",str(FPS),
               "-vcodec","png","-i","-","-vf","scale=1600:1000,ass=callouts.ass","-an"]
    command += (["check-%d.png"] if proof else
                ["-c:v","libx264","-threads","6","-preset","slow","-crf","16","-pix_fmt","yuv420p",
                 "-movflags","+faststart","../pod-mk1b-exploded.mp4"])
    with subprocess.Popen(command,cwd=path,stdin=subprocess.PIPE) as enc:
        for f in frames:
            enc.stdin.write((path/f"{f:03}.png").read_bytes())
        enc.stdin.close()
        if enc.wait():
            raise SystemExit("FFmpeg failed")
    print(f"{len(frames)} frames at {FPS} fps")


if __name__ == "__main__":
    main()
