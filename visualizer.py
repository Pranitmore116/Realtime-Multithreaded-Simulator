import queue
import tkinter as tk


class Visualizer:
    def __init__(self, parent, num_threads):
        self.parent = parent
        self.num_threads = num_threads

        # FIXED BACKGROUND — replaces broken transparent color
        self.canvas = tk.Canvas(
            parent,
            width=800,
            height=260,
            bg="#DCE3EC",     # MATCHES main.py background
            highlightthickness=0
        )
        self.canvas.pack()

        self.thread_objects = {}
        self.thread_glow = {}
        self._update_queue = queue.Queue()
        self.create_threads()
        self.canvas.after(20, self._process_queue)


    # ---------------------------------------------------------------
    # Create glowing circles for threads
    # ---------------------------------------------------------------
    def create_threads(self):
        spacing = 800 // (self.num_threads + 1)
        x_pos = spacing

        for tid in range(self.num_threads):
            # Glow (drawn underneath the main circle)
            glow = self.canvas.create_oval(
                x_pos - 40, 120 - 40,
                x_pos + 40, 120 + 40,
                fill="#DCE3EC",
                outline=""
            )

            # Main circle
            circle = self.canvas.create_oval(
                x_pos - 25, 120 - 25,
                x_pos + 25, 120 + 25,
                fill="#AAAAAA",
                outline=""
            )

            self.thread_objects[tid] = circle
            self.thread_glow[tid] = glow
            x_pos += spacing

        self.canvas.update()


    # ---------------------------------------------------------------
    # Thread State Colors
    # ---------------------------------------------------------------
    def get_colors(self, state):
        # Tkinter only accepts 6-digit #RRGGBB hex colors; blend outer glow over #DCE3EC.
        if state == "READY":
            return ("#F0C75E", "#E3D9BD")
        elif state == "RUNNING":
            return ("#50FA7B", "#7FF2A0")
        elif state == "WAITING":
            return ("#4A90E2", "#ABC7E8")
        elif state == "TERMINATED":
            return ("#FF5C5C", "#E8B6BC")
        return ("#AAAAAA", "#DCE3EC")


    # ---------------------------------------------------------------
    # Update circle colors & glow (thread-safe via mainloop queue)
    # ---------------------------------------------------------------
    def update_state(self, tid, state):
        self._update_queue.put((tid, state))

    def _process_queue(self):
        try:
            while True:
                tid, state = self._update_queue.get_nowait()
                self._apply_state(tid, state)
        except queue.Empty:
            pass
        try:
            if self.canvas.winfo_exists():
                self.canvas.after(20, self._process_queue)
        except tk.TclError:
            pass

    def _apply_state(self, tid, state):
        if tid not in self.thread_objects:
            return
        fill_color, glow_color = self.get_colors(state)

        circle = self.thread_objects[tid]
        glow = self.thread_glow[tid]

        self.canvas.itemconfig(circle, fill=fill_color)
        self.canvas.itemconfig(glow, fill=glow_color)

        if state == "RUNNING":
            self.pulse_effect(glow)

    # ---------------------------------------------------------------
    # Breathing glow animation (main-thread scheduled)
    # ---------------------------------------------------------------
    def pulse_effect(self, glow_id, step=0):
        try:
            if not self.canvas.winfo_exists():
                return
            coords = self.canvas.coords(glow_id)
            if len(coords) != 4:
                return
            cx = 0.5 * (coords[0] + coords[2])
            cy = 0.5 * (coords[1] + coords[3])
            if step < 6:
                self.canvas.scale(glow_id, cx, cy, 1.03, 1.03)
                self.canvas.after(30, self.pulse_effect, glow_id, step + 1)
            elif step < 12:
                self.canvas.scale(glow_id, cx, cy, 0.97, 0.97)
                self.canvas.after(30, self.pulse_effect, glow_id, step + 1)
        except tk.TclError:
            pass
