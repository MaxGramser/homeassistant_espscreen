// The overview (app 0.4.0): every screen of the home with its home page, drawn by the screen's own firmware
// (components/HomeView.vue). Nothing selected is the add-on's home.

// The smallest screen there is: what a screen is drawn as while the add-on has said nothing of its shape.
export const SMALLEST = { width: 320, height: 240, columns: 2, rows: 3, dpi: 143, look: "compact" };

/** Whether a screen has a home page to show: a saved document whose home page is there. */
export function hasHomePage(screen: { page_document?: unknown }): boolean {
  const record = screen.page_document as { format?: string; layout?: { pages: { id: string }[]; homePageId?: string } } | undefined;
  return record?.format === "pages-v2" && Boolean(record.layout?.pages.length);
}
