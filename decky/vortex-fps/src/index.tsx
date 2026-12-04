import {
  DropdownItem,
  PanelSection,
  PanelSectionRow,
  SliderField,
  ToggleField,
  staticClasses,
} from "@decky/ui";
import { callable, definePlugin } from "@decky/api";
import { useEffect, useRef, useState } from "react";
import { FaTachometerAlt } from "react-icons/fa";

type State = {
  enabled: boolean;
  scale: number;
  position: string;
  graph: boolean;
  background: number;
  found: boolean;
  steam_off: boolean;
};

const getState = callable<[], State>("get_state");
const setSettings = callable<[Partial<State>], State>("set_settings");

const POSITIONS = [
  { data: "top-left", label: "Arriba a la izquierda" },
  { data: "top-right", label: "Arriba a la derecha" },
  { data: "top-center", label: "Arriba en el centro" },
  { data: "bottom-left", label: "Abajo a la izquierda" },
  { data: "bottom-right", label: "Abajo a la derecha" },
];

function Content() {
  const [s, setS] = useState<State | null>(null);
  const timer = useRef<number | undefined>(undefined);

  useEffect(() => {
    getState().then(setS);
    const id = window.setInterval(() => getState().then(setS), 2000);
    return () => window.clearInterval(id);
  }, []);

  // Sliders send many values while dragging: apply the last one after a short pause.
  const change = (patch: Partial<State>, delay = 0) => {
    setS((old) => (old ? { ...old, ...patch } : old));
    window.clearTimeout(timer.current);
    timer.current = window.setTimeout(() => setSettings(patch).then(setS), delay);
  };

  if (!s) return <PanelSection title="VorteX FPS">Cargando…</PanelSection>;

  let status = "";
  if (!s.found) status = "No se encuentra el overlay de rendimiento (solo funciona en el modo juego).";
  else if (s.enabled && s.steam_off)
    status = "Activa el overlay de rendimiento de Steam (nivel 1 o más) para ver los FPS.";

  return (
    <PanelSection title="VorteX FPS">
      <PanelSectionRow>
        <ToggleField
          label="FPS grandes para grabar"
          description="Sustituye el overlay de rendimiento de Steam por un contador de FPS grande."
          checked={s.enabled}
          onChange={(v) => change({ enabled: v })}
        />
      </PanelSectionRow>
      {status && (
        <PanelSectionRow>
          <div style={{ fontSize: "12px", color: "#ffb84d" }}>{status}</div>
        </PanelSectionRow>
      )}
      <PanelSectionRow>
        <SliderField
          label="Tamaño"
          value={s.scale}
          min={1}
          max={5}
          step={0.25}
          showValue
          editableValue
          onChange={(v) => change({ scale: v }, 400)}
        />
      </PanelSectionRow>
      <PanelSectionRow>
        <DropdownItem
          label="Posición"
          rgOptions={POSITIONS}
          selectedOption={s.position}
          onChange={(o) => change({ position: o.data })}
        />
      </PanelSectionRow>
      <PanelSectionRow>
        <SliderField
          label="Opacidad del fondo"
          value={s.background}
          min={0}
          max={100}
          step={5}
          showValue
          onChange={(v) => change({ background: v }, 400)}
        />
      </PanelSectionRow>
      <PanelSectionRow>
        <ToggleField
          label="Gráfica de tiempo de fotograma"
          description="Muestra la estabilidad (tirones) bajo los FPS."
          checked={s.graph}
          onChange={(v) => change({ graph: v })}
        />
      </PanelSectionRow>
    </PanelSection>
  );
}

export default definePlugin(() => ({
  name: "VorteX FPS",
  titleView: <div className={staticClasses.Title}>VorteX FPS</div>,
  content: <Content />,
  icon: <FaTachometerAlt />,
}));
