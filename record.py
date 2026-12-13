
import serial
import tkinter as tk
import wave
import struct
import time
import subprocess
from collections import deque

PORT = "/dev/ttyUSB0"
BAUD = 460800
N = 500
WAV_FILE = "capture.wav"

ser = serial.Serial(PORT, BAUD, timeout=0)

samples = deque(maxlen=N)
buffer = b""

vmin = float("inf")
vmax = float("-inf")

recording = False
recorded = []
record_start = 0

root = tk.Tk()
root.title("MAX9814 - Live Waveform")

canvas = tk.Canvas(
    root, width=900, height=400, bg="#111111"
)
canvas.pack(fill="both", expand=True)

toolbar = tk.Frame(root)
toolbar.pack(fill="x")

status = tk.StringVar(value="Ready to record")


def read_serial():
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

                if recording:
                    recorded.append(v)

        except ValueError:
            pass


def update():
    read_serial()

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

        canvas.create_line(
            *points, fill="#00ff88", width=1.5
        )

        canvas.create_text(
            10, 10,
            anchor="nw",
            fill="white",
            text=f"Min: {vmin} | Max: {vmax} | P-P: {vmax-vmin}"
        )

    if recording:
        duration = time.monotonic() - record_start
        status.set(f"Recording: {duration:.1f} s")

    root.after(30, update)


def toggle_record():
    global recording, recorded, record_start

    if not recording:
        read_serial()
        recorded = []
        record_start = time.monotonic()
        recording = True

        record_btn.config(text="Stop recording")
        play_btn.config(state="disabled")

    else:
        read_serial()
        duration = time.monotonic() - record_start
        recording = False

        record_btn.config(text="Record")

        if len(recorded) < 2:
            status.set("No audio captured")
            return

        # Estimate actual sample rate
        sample_rate = max(1, round(len(recorded) / duration))

        # Remove microphone DC offset
        mean = sum(recorded) / len(recorded)
        audio = [v - mean for v in recorded]

        # Normalize to signed 16-bit PCM
        peak = max(1, max(abs(v) for v in audio))
        audio = [
            int(v / peak * 30000)
            for v in audio
        ]

        # Save as mono WAV
        with wave.open(WAV_FILE, "wb") as f:
            f.setnchannels(1)
            f.setsampwidth(2)
            f.setframerate(sample_rate)
            f.writeframes(
                struct.pack(f"<{len(audio)}h", *audio)
            )

        status.set(
            f"Saved {duration:.1f} s | "
            f"{sample_rate} Hz | "
            f"{len(audio)} samples"
        )

        play_btn.config(state="normal")


def play_audio():
    try:
        subprocess.Popen(["aplay", "-q", WAV_FILE])
    except OSError as e:
        status.set(f"Playback error: {e}")


def reset_range(event=None):
    global vmin, vmax

    if samples:
        vmin = min(samples)
        vmax = max(samples)


record_btn = tk.Button(
    toolbar, text="Record", command=toggle_record
)
record_btn.pack(side="left", padx=5, pady=5)

play_btn = tk.Button(
    toolbar, text="Play recording",
    command=play_audio, state="disabled"
)
play_btn.pack(side="left", padx=5)

reset_btn = tk.Button(
    toolbar, text="Reset range", command=reset_range
)
reset_btn.pack(side="left", padx=5)

tk.Label(root, textvariable=status).pack(pady=5)

root.bind("r", reset_range)

update()

try:
    root.mainloop()
finally:
    ser.close()
