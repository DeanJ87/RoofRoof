// Part buttons for a 3D viewer on the docs (Build & order: the drive box).
// Each button in a `.rr-model` block carries the model's path in data-src
// (relative to the page) and its description in data-alt; pressing it loads
// that part into the block's <model-viewer> (assets/javascripts/vendor/
// model-viewer.min.js, copied in by web/scripts/vendor-model-viewer.mjs).
// A button with data-action="rotate" switches the slow turning on and off.
(function () {
  document.querySelectorAll('.rr-model').forEach(function (block) {
    var viewer = block.querySelector('model-viewer');
    var status = block.querySelector('.rr-model-status');
    var buttons = block.querySelectorAll('button[data-src]');
    if (!viewer) return;

    buttons.forEach(function (button) {
      button.addEventListener('click', function () {
        buttons.forEach(function (other) {
          other.setAttribute('aria-pressed', other === button ? 'true' : 'false');
        });
        viewer.setAttribute('alt', button.dataset.alt);
        viewer.setAttribute('src', button.dataset.src);
        if (status) status.textContent = 'Showing: ' + button.textContent.trim() + '.';
      });
    });

    // The turning on/off button (WCAG 2.2.2: moving content can be stopped).
    // Off from the start for anyone who asks for reduced motion.
    var turn = block.querySelector('button[data-action="rotate"]');
    var setTurning = function (on) {
      if (on) viewer.setAttribute('auto-rotate', '');
      else viewer.removeAttribute('auto-rotate');
      if (turn) turn.setAttribute('aria-pressed', on ? 'true' : 'false');
    };
    if (window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches) setTurning(false);
    if (turn) {
      turn.addEventListener('click', function () {
        setTurning(!viewer.hasAttribute('auto-rotate'));
      });
    }

    // No WebGL, or a model that won't load: say so instead of an empty box.
    viewer.addEventListener('error', function () {
      if (status) status.textContent = 'The 3D view could not load in this browser. The pictures above show the same parts.';
    });
  });
})();
