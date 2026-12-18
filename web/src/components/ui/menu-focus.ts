// A menu that closes gives the focus back to the thing it opened on. An item that put the focus somewhere itself (Rename:
// the name's field, ready to be typed over) keeps it there, and so does a second menu opened meanwhile: taking the focus
// back from either undid what the item was chosen for.
export function keepsFocus(event: Event) {
  const active = document.activeElement;
  if (active?.closest("[role='menu']") || active?.matches("input, textarea, [contenteditable='true']")) event.preventDefault();
}
