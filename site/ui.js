// Pick a starting guide. The radio controls also work without JavaScript.
if (/Macintosh/.test(navigator.userAgent) && navigator.maxTouchPoints < 2) {
  document.querySelector('#mac-os').checked = true;
}
