// Which race is on. The page and the leaderboard both ask here, so that they agree.
const DAY_MS = 24 * 60 * 60 * 1000;

// The day changes at 00:00 UTC, and the date steps through the tracks, each of them
// { name, mark }. The mark stands for the track's text and the physics together. A race
// is named after everything that decides a time, so a new day, an edited track and
// changed physics each start an empty board.
export function raceAt(time, tracks) {
  const number = Math.floor(time / DAY_MS), track = tracks[number % tracks.length];
  const day = new Date(number * DAY_MS).toISOString().slice(0, 10);
  return { day, track, race: `${day} ${track.name} ${track.mark}`, msLeft: (number + 1) * DAY_MS - time };
}
