import serial
import tkinter as tk
from collections import deque

PORT = "/dev/ttyUSB0"
# BAUD = 115200
BAUD = 460800
N = 500

ser = serial.Serial(PORT, BAUD, timeout=0)
samples = deque(maxlen=N)
buffer = b""

vmin = float("inf")
vmax = float("-inf")

root = tk.Tk()
root.title("MAX9814 - Live Waveform")

canvas = tk.Canvas(root, width=900, height=400, bg="#111111")
canvas.pack(fill="both", expand=True)


def update():
    global buffer, vmin, vmax

    buffer += ser.read(ser.in_waiting)
    lines = buffer.split(b"\n")
    buffer = lines.pop()

    for line in lines:
        try:
            v = int(line)
            if 0 <= v <= 4095:
                samples.append(v)
                vmin = min(vmin, v)
                vmax = max(vmax, v)
        except ValueError:
            pass

    w = canvas.winfo_width()
    h = canvas.winfo_height()

    canvas.delete("all")

    if len(samples) > 1:
        span = max(vmax - vmin, 1)
        points = []

        for i, v in enumerate(samples):
            x = i * w / (N - 1)
            y = h * 0.95 - (v - vmin) / span * h * 0.9
            points.extend((x, y))

        canvas.create_line(*points, fill="#00ff88", width=1.5)

        canvas.create_text(
            10, 10, anchor="nw", fill="white",
            text=f"Min: {vmin} | Max: {vmax} | P-P: {vmax-vmin}"
        )

    root.after(30, update)


def reset_range(event=None):
    global vmin, vmax

    if samples:
        vmin = min(samples)
        vmax = max(samples)


root.bind("r", reset_range)

update()
root.mainloop()
ser.close()