// The page's canvas, for Emscripten's GL (docs/web-port.md, phase 3).
//
// With -sOFFSCREENCANVAS_SUPPORT, emscripten_webgl_create_context("#canvas") looks for the canvas in
// GL.offscreenCanvases, the list of canvases that Emscripten itself transferred to this thread, and not in
// Module['canvas'] (libhtml5.js' findCanvasEventTarget). This build's canvas is the page's own, transferred to this
// worker by www/boot.js, which puts it in Module['offscreenCanvas']: registering it under "#canvas" is what lets the
// window layer (platform/window_webgl.cpp) name it, and emscripten_get_canvas_element_size and
// emscripten_set_canvas_element_size resolve it the same way.
mergeInto(LibraryManager.library, {
    gtasa_register_canvas__deps: ['$GL'],
    gtasa_register_canvas: function () {
        var canvas = Module['offscreenCanvas'];
        if (canvas && typeof GL !== 'undefined')
            GL.offscreenCanvases['canvas'] = canvas;
    },
});
