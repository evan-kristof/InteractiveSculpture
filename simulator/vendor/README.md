# Vendored libraries

## three.js r187

MIT licence, see [`three/LICENSE`](three/LICENSE). <https://threejs.org>

Vendored so that the simulator works from a checkout, offline, and from GitHub Pages without a build step or a CDN.

- `three/three.module.min.js` is the npm package's ES module build (`three@0.187.0`, `build/three.module.js` and the core chunk it imports), bundled into one file and minified with esbuild:

  ```bash
  npx esbuild node_modules/three/build/three.module.js --bundle --format=esm --minify --legal-comments=inline --outfile=three.module.min.js
  ```

- `three/addons/` holds the files from the package's `examples/jsm` directory that the simulator imports (EffectComposer, RenderPass, ShaderPass, UnrealBloomPass, SMAAPass, OutputPass, OrbitControls, RoundedBoxGeometry, RoomEnvironment, Reflector) and the files those import, unmodified.

`index.html` maps the bare specifiers `three` and `three/addons/` to these paths with an import map.

To update: install the new version with npm, repeat the two steps, and check the simulator. The scene uses a few things that have changed between releases before (shadow map types, tone mapping, the Reflector's shader), so read the release notes.
