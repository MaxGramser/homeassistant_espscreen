// How often something that moves by itself is drawn (a name that rolls by on a card, the overview's screens): as often as
// it wants to, but never for more than a sixth of this computer's time. What a drawing took says how fast the computer
// is, so a small laptop draws the same picture a few times a second and stays as quick under the hand as a large one.
const SHARE = 6;
/** The milliseconds until the next drawing: `wanted`, or more where the last one took `spent`. */
export const paced = (spent: number, wanted: number) => Math.max(wanted, Math.round(spent * SHARE));
