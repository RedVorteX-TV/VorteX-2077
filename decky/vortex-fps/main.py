"""VorteX FPS: big, recording-friendly FPS counter for Steam's game mode (gamescope + mangoapp).

Steam's performance overlay is drawn by mangoapp (MangoHud), which reads a config file whose path is in its
MANGOHUD_CONFIGFILE environment variable; Steam rewrites that file when the overlay level changes. While the plugin
is on, every non-zero overlay level is replaced by our layout (only FPS, large font, chosen corner); level 0 (off) is
left alone, so the counter shows when the user turns Steam's overlay on. Turning the plugin off puts Steam's own
config back.
"""
import asyncio
import json
import os

import decky

MARK = "# vortex_fps"
POSITIONS = ("top-left", "top-right", "bottom-left", "bottom-right", "top-center")
DEFAULTS = {
    "enabled": False,
    "scale": 2.5,          # font_scale
    "position": "top-left",
    "graph": False,        # frametime graph under the number
    "background": 40,      # background opacity, %
}


def settings_path() -> str:
    return os.path.join(decky.DECKY_PLUGIN_SETTINGS_DIR, "settings.json")


def load_settings() -> dict:
    s = dict(DEFAULTS)
    try:
        with open(settings_path(), "r", encoding="utf-8") as f:
            s.update({k: v for k, v in json.load(f).items() if k in DEFAULTS})
    except (OSError, ValueError):
        pass
    if s["position"] not in POSITIONS:
        s["position"] = DEFAULTS["position"]
    s["scale"] = min(5.0, max(1.0, float(s["scale"])))
    s["background"] = min(100, max(0, int(s["background"])))
    return s


def save_settings(s: dict) -> None:
    os.makedirs(decky.DECKY_PLUGIN_SETTINGS_DIR, exist_ok=True)
    with open(settings_path(), "w", encoding="utf-8") as f:
        json.dump(s, f, indent=2)


def find_mangoapp_config() -> str:
    """MANGOHUD_CONFIGFILE of the running mangoapp ("" when there is none: desktop mode, or not started yet)."""
    for pid in os.listdir("/proc"):
        if not pid.isdigit():
            continue
        try:
            with open(f"/proc/{pid}/cmdline", "rb") as f:
                cmd = f.read().split(b"\0")[0]
            if not os.path.basename(cmd).startswith(b"mangoapp"):
                continue
            with open(f"/proc/{pid}/environ", "rb") as f:
                for var in f.read().split(b"\0"):
                    if var.startswith(b"MANGOHUD_CONFIGFILE="):
                        return var.split(b"=", 1)[1].decode()
        except OSError:
            continue
    return ""


def is_off_level(cfg: str) -> bool:
    return any(line.strip() == "no_display" for line in cfg.splitlines())


def our_config(steam_cfg: str, s: dict) -> str:
    # Keep what Steam needs from its own file (control socket, mangoapp_steam, FSR/NIS sharpness values).
    keep = [l for l in steam_cfg.splitlines()
            if l.startswith(("control=", "fsr_steam", "nis_steam")) or l.strip() == "mangoapp_steam"]
    lines = [MARK] + keep + [
        "legacy_layout=0",
        "fps",
        f"font_scale={s['scale']:.2f}",
        f"position={s['position']}",
        f"background_alpha={s['background'] / 100:.2f}",
        "text_outline",
        "round_corners=8",
        "hud_no_margin",
    ]
    if s["graph"]:
        lines += ["frame_timing=1", "frametime=0", "hud_compact"]
    else:
        lines += ["fps_only"]
    return "\n".join(lines) + "\n"


class Plugin:
    async def _main(self):
        self.settings = load_settings()
        self.steam_cfg = ""     # last config Steam itself wrote
        self.path = ""
        self.task = asyncio.get_event_loop().create_task(self._watch())
        decky.logger.info("VorteX FPS started")

    async def _unload(self):
        if getattr(self, "task", None):
            self.task.cancel()
        self._restore()
        decky.logger.info("VorteX FPS stopped")

    async def _uninstall(self):
        self._restore()

    # --- called from the frontend ---
    async def get_state(self) -> dict:
        state = dict(self.settings)
        state["found"] = bool(self.path and os.path.exists(self.path))
        state["steam_off"] = is_off_level(self.steam_cfg) if self.steam_cfg else True
        return state

    async def set_settings(self, new: dict) -> dict:
        for k in DEFAULTS:
            if k in new:
                self.settings[k] = new[k]
        save_settings(self.settings)
        self.settings = load_settings()
        self._apply()
        return await self.get_state()

    # --- internals ---
    def _read(self) -> str:
        try:
            with open(self.path, "r", encoding="utf-8") as f:
                return f.read()
        except OSError:
            return ""

    def _write(self, text: str) -> None:
        try:
            with open(self.path, "w", encoding="utf-8") as f:
                f.write(text)
        except OSError as e:
            decky.logger.error(f"cannot write {self.path}: {e}")

    def _apply(self) -> None:
        if not self.path:
            return
        cur = self._read()
        if not cur.startswith(MARK):
            self.steam_cfg = cur   # Steam wrote it (new level, or first look)
        if not self.steam_cfg:
            return
        if self.settings["enabled"] and not is_off_level(self.steam_cfg):
            want = our_config(self.steam_cfg, self.settings)
            if cur != want:
                self._write(want)
        elif cur.startswith(MARK):
            self._write(self.steam_cfg)

    def _restore(self) -> None:
        if self.path and self.steam_cfg and self._read().startswith(MARK):
            self._write(self.steam_cfg)

    async def _watch(self):
        while True:
            try:
                if not self.path or not os.path.exists(self.path):
                    self.path = find_mangoapp_config()
                    self.steam_cfg = ""
                    if self.path:
                        decky.logger.info(f"mangoapp config: {self.path}")
                self._apply()
            except Exception as e:  # never let the watcher die
                decky.logger.error(f"watch: {e}")
            await asyncio.sleep(1)
