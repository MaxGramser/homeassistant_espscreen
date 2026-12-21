// A sensor's history as the add-on sends it (history-preview, asked for by the entities store, stores/entities.ts). The
// graph on a card is the firmware's own drawing (render_graph), cut from the editor's firmware preview like every card.
export type HistoryPreview = { start: number; end: number; values: (number | null)[]; dom?: [number, number]; hi?: [number, number]; lo?: [number, number]; unit: string };
