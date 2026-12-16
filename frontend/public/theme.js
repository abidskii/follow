// Restore the palette before the first paint, including on direct Gmail links.
try {
  if (localStorage.getItem('follow.theme') === 'light') {
    document.documentElement.dataset.theme = 'light';
  }
} catch {
  // Storage can be disabled. The switch still works for this visit.
}
