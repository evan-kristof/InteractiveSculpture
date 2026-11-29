/**
 * scene.js - the sculpture in 3D.
 *
 * Everything is built from code (no model files): aluminium members with a diffused LED
 * channel on each face, gusset plates shaped to the members they join, bolts, a pinned and a
 * roller pier, S-type load cells on hangers, brass weights, a plinth and a dark gallery floor
 * that mirrors the light.
 *
 * What the LEDs show is not animated here. Each member's LED channel is a texture that is
 * filled, every frame, with the bytes the firmware would clock out to a real strip.
 *
 * SPDX-License-Identifier: MIT
 */
import * as THREE from 'three';
import { RoundedBoxGeometry } from 'three/addons/geometries/RoundedBoxGeometry.js';
import { Reflector } from 'three/addons/objects/Reflector.js';
import { EffectComposer } from 'three/addons/postprocessing/EffectComposer.js';
import { OutputPass } from 'three/addons/postprocessing/OutputPass.js';
import { RenderPass } from 'three/addons/postprocessing/RenderPass.js';
import { ShaderPass } from 'three/addons/postprocessing/ShaderPass.js';
import { UnrealBloomPass } from 'three/addons/postprocessing/UnrealBloomPass.js';

// ---- dimensions (metres) ------------------------------------------------------------------
export const PIER_HEIGHT = 0.46;     // bottom chord above the plinth
const MEMBER_H = 0.026;              // member section, in the plane of the truss
const MEMBER_T = 0.020;              // member section, thickness
const STRIP_W = 0.012;               // LED channel width
const END_INSET = 0.022;             // members start this far from the joint centre
const GUSSET_REACH = 0.074;          // how far a gusset plate runs along each member
const GUSSET_WIDTH = 0.050;
const PLATE_T = 0.004;
const FLOOR_BOUNCE_DEPTH = 0.6;      // sparks bounce on the floor within this depth
const LED_GAIN = 5.5;                // LED full duty -> scene radiance (drives the bloom)
const SHARP_LAYER = 1;               // small glinting parts: drawn by the camera, not by the floor mirror

function seededRandom(seed) {
  let s = seed >>> 0 || 1;
  return () => {
    s ^= s << 13; s >>>= 0;
    s ^= s >>> 17;
    s ^= s << 5; s >>>= 0;
    return s / 4294967296;
  };
}

/**
 * Greyscale noise texture: `streak` > 1 stretches it sideways (brushed metal). Values lie in
 * floor..1. A roughness map needs a floor: it multiplies the material's roughness, and where
 * it dips towards zero the metal turns into a mirror that throws needle-sharp glints.
 */
function noiseTexture(size, streak, seed, contrast = 1, floor = 0) {
  const canvas = document.createElement('canvas');
  canvas.width = canvas.height = size;
  const context = canvas.getContext('2d');
  const image = context.createImageData(size, size);
  const random = seededRandom(seed);
  const cells = Math.max(1, Math.round(size / streak));
  for (let y = 0; y < size; y++) {
    let value = random();
    for (let x = 0; x < size; x++) {
      if (x % Math.max(1, Math.round(size / cells)) === 0) value = value * 0.6 + random() * 0.4;
      const fine = random();
      const v = floor + (1 - floor) * Math.max(0, Math.min(1, 0.5 + (value * 0.7 + fine * 0.3 - 0.5) * contrast));
      const i = (y * size + x) * 4;
      image.data[i] = image.data[i + 1] = image.data[i + 2] = Math.round(v * 255);
      image.data[i + 3] = 255;
    }
  }
  context.putImageData(image, 0, 0);
  const texture = new THREE.CanvasTexture(canvas);
  texture.wrapS = texture.wrapT = THREE.RepeatWrapping;
  texture.anisotropy = 4;
  return texture;
}

function convexHull(points) {
  const sorted = [...points].sort((p, q) => p.x - q.x || p.y - q.y);
  const cross = (o, a, b) => (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
  const lower = [];
  for (const p of sorted) {
    while (lower.length >= 2 && cross(lower[lower.length - 2], lower[lower.length - 1], p) <= 0) lower.pop();
    lower.push(p);
  }
  const upper = [];
  for (const p of sorted.reverse()) {
    while (upper.length >= 2 && cross(upper[upper.length - 2], upper[upper.length - 1], p) <= 0) upper.pop();
    upper.push(p);
  }
  return lower.slice(0, -1).concat(upper.slice(0, -1));
}

/** A closed polygon as a Shape with rounded corners. */
function roundedPolygon(points, radius) {
  const shape = new THREE.Shape();
  const n = points.length;
  for (let i = 0; i < n; i++) {
    const prev = points[(i + n - 1) % n];
    const current = points[i];
    const next = points[(i + 1) % n];
    const inLength = Math.hypot(current.x - prev.x, current.y - prev.y);
    const outLength = Math.hypot(next.x - current.x, next.y - current.y);
    const r = Math.min(radius, inLength / 2.2, outLength / 2.2);
    const start = { x: current.x + (prev.x - current.x) / inLength * r, y: current.y + (prev.y - current.y) / inLength * r };
    const end = { x: current.x + (next.x - current.x) / outLength * r, y: current.y + (next.y - current.y) / outLength * r };
    if (i === 0) shape.moveTo(start.x, start.y); else shape.lineTo(start.x, start.y);
    shape.quadraticCurveTo(current.x, current.y, end.x, end.y);
  }
  shape.closePath();
  return shape;
}

/**
 * Caps highlights before the bloom. A one-pixel glint of a spotlight on a polished bolt can
 * be a hundred times brighter than anything else in the frame; unclamped, the bloom pass
 * turns it into a fog bank.
 */
const ClampShader = {
  uniforms: { tDiffuse: { value: null }, ceiling: { value: 1.9 } },
  vertexShader: /* glsl */`
    varying vec2 vUv;
    void main() { vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }`,
  fragmentShader: /* glsl */`
    uniform sampler2D tDiffuse;
    uniform float ceiling;
    varying vec2 vUv;
    void main() {
      vec3 colour = texture2D(tDiffuse, vUv).rgb;
      float peak = max(colour.r, max(colour.g, colour.b));
      // Scale rather than clip each channel, so a bright colour keeps its hue.
      if (peak > ceiling) colour *= ceiling / peak;
      gl_FragColor = vec4(colour, 1.0);
    }`,
};

const FinishShader = {
  uniforms: {
    tDiffuse: { value: null },
    time: { value: 0 },
    grain: { value: 0.009 },
    vignette: { value: 0.36 },
    aberration: { value: 0.00028 },
  },
  vertexShader: /* glsl */`
    varying vec2 vUv;
    void main() { vUv = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }`,
  fragmentShader: /* glsl */`
    uniform sampler2D tDiffuse;
    uniform float time, grain, vignette, aberration;
    varying vec2 vUv;
    float hash(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233)) + time * 37.0) * 43758.5453); }
    void main() {
      vec2 centred = vUv - 0.5;
      float r2 = dot(centred, centred);
      // A real lens: a hint of colour fringing towards the corners, darker corners, grain.
      vec2 shift = centred * r2 * aberration * 40.0;
      vec3 colour = vec3(texture2D(tDiffuse, vUv + shift).r, texture2D(tDiffuse, vUv).g, texture2D(tDiffuse, vUv - shift).b);
      colour *= 1.0 - vignette * smoothstep(0.08, 0.62, r2);
      float luminance = dot(colour, vec3(0.299, 0.587, 0.114));
      colour += (hash(gl_FragCoord.xy) - 0.5) * grain * (0.35 + 0.65 * (1.0 - clamp(luminance, 0.0, 1.0)));
      gl_FragColor = vec4(max(colour, 0.0), 1.0);
    }`,
};

export class SculptureScene {
  /**
   * @param canvas   where to draw
   * @param options  { width, height, pixelRatio, quality: 'high' | 'low', seed }
   */
  constructor(canvas, options = {}) {
    this.quality = options.quality ?? 'high';
    const high = this.quality === 'high';
    this.off = new Set((options.off ?? '').split(',').filter(Boolean));  // debugging: parts to leave out
    this.renderer = new THREE.WebGLRenderer({ canvas, antialias: false, powerPreference: 'high-performance', preserveDrawingBuffer: true });
    this.renderer.setPixelRatio(options.pixelRatio ?? 1);
    this.renderer.shadowMap.enabled = true;
    this.renderer.shadowMap.type = THREE.PCFShadowMap;
    const tones = { aces: THREE.ACESFilmicToneMapping, agx: THREE.AgXToneMapping, neutral: THREE.NeutralToneMapping };
    this.renderer.toneMapping = tones[options.tone] ?? THREE.AgXToneMapping;
    this.renderer.toneMappingExposure = options.exposure ?? 1.0;

    this.scene = new THREE.Scene();
    this.scene.background = new THREE.Color(0x050608);
    this.scene.fog = new THREE.Fog(0x050608, 5, 14);
    this.camera = new THREE.PerspectiveCamera(28, 16 / 9, 0.05, 80);
    this.camera.layers.enable(SHARP_LAYER);
    this.cameraBase = { position: new THREE.Vector3(0.4, 0.95, 4.4), target: new THREE.Vector3(0, 0.52, 0) };
    this.random = seededRandom(options.seed ?? 7);
    this.clock = 0;

    this.#materials();
    this.#room(high);
    this.#lights(high);
    this.#sparks();

    const size = new THREE.Vector2(options.width ?? 1280, options.height ?? 720);
    const target = new THREE.WebGLRenderTarget(size.x, size.y, { type: THREE.HalfFloatType, samples: high ? 4 : 0 });
    this.composer = new EffectComposer(this.renderer, target);
    this.composer.addPass(new RenderPass(this.scene, this.camera));
    this.composer.addPass(new ShaderPass(ClampShader));
    this.bloom = new UnrealBloomPass(size.clone(), 0.5, 0.4, 0.62);
    if (!this.off.has('bloom')) this.composer.addPass(this.bloom);
    this.finish = new ShaderPass(FinishShader);
    if (!this.off.has('finish')) this.composer.addPass(this.finish);
    this.composer.addPass(new OutputPass());
    this.resize(size.x, size.y);

    this.sculpture = null;
    this.freeCamera = false;
  }

  resize(width, height) {
    this.renderer.setSize(width, height, false);
    this.composer.setSize(width, height);
    this.camera.aspect = width / height;
    this.camera.updateProjectionMatrix();
  }

  // ---- materials ----------------------------------------------------------------------------

  #materials() {
    const grain = noiseTexture(256, 24, 11, 1.0);            // relief of the brushing
    grain.repeat.set(6, 1);
    const brushed = noiseTexture(256, 24, 11, 1.0, 0.55);    // ... and how it scatters light
    brushed.repeat.set(6, 1);
    const speckle = noiseTexture(256, 1, 23, 0.8, 0.6);
    speckle.repeat.set(3, 3);
    this.mat = {
      aluminium: new THREE.MeshStandardMaterial({ color: 0xb4b8be, metalness: 1.0, roughness: 0.5, roughnessMap: brushed, bumpMap: grain, bumpScale: 0.15 }),
      steel: new THREE.MeshStandardMaterial({ color: 0x1d2024, metalness: 0.85, roughness: 0.6, roughnessMap: speckle }),
      bolt: new THREE.MeshStandardMaterial({ color: 0xc8ccd3, metalness: 1.0, roughness: 0.46 }),
      brass: new THREE.MeshStandardMaterial({ color: 0xb8923f, metalness: 1.0, roughness: 0.4, roughnessMap: brushed }),
      cell: new THREE.MeshStandardMaterial({ color: 0x9ea4ab, metalness: 1.0, roughness: 0.4 }),
      rubber: new THREE.MeshStandardMaterial({ color: 0x0c0c0d, metalness: 0.0, roughness: 0.7 }),
      pier: new THREE.MeshStandardMaterial({ color: 0x5b6067, metalness: 0.55, roughness: 0.62, roughnessMap: speckle }),
    };
  }

  // ---- surroundings -------------------------------------------------------------------------

  #room(high) {
    const floorY = 0;
    // A polished dark floor: a mirror underneath, a mostly opaque dark sheet on top of it.
    // The mirror image is rendered small and stretched over the frame, which turns a one-pixel
    // glint into a star on the floor. Two measures: the bolt heads (the usual culprits) are
    // left out of the mirror - they live on SHARP_LAYER, which its camera does not see - and
    // what the mirror returns is capped, white light harder than the colours of the LEDs.
    const mirrorShader = {
      ...Reflector.ReflectorShader,
      fragmentShader: Reflector.ReflectorShader.fragmentShader.replace(
        'vec4 base = texture2DProj( tDiffuse, vUv );',
        `vec4 base = texture2DProj( tDiffuse, vUv );
\t\t\tfloat peak = max( base.r, max( base.g, max( base.b, 1e-4 ) ) );
\t\t\tfloat limit = mix( 1.5, 3.0, ( peak - min( base.r, min( base.g, base.b ) ) ) / peak );
\t\t\tbase.rgb *= min( 1.0, limit / peak );`),
    };
    if (mirrorShader.fragmentShader === Reflector.ReflectorShader.fragmentShader) console.warn('scene: mirror highlight cap not applied');
    const mirror = new Reflector(new THREE.PlaneGeometry(40, 40), {
      textureWidth: high ? 1024 : 512, textureHeight: high ? 576 : 288, color: 0x8c8c8c, clipBias: 0.002, shader: mirrorShader,
    });
    mirror.rotation.x = -Math.PI / 2;
    mirror.position.y = floorY - 0.001;
    mirror.getReflectionCamera(this.camera).layers.disable(SHARP_LAYER);  // it starts as a copy of ours
    if (!this.off.has('mirror')) this.scene.add(mirror);

    const concrete = noiseTexture(512, 2, 5, 0.55);
    concrete.repeat.set(14, 14);
    const sheet = new THREE.Mesh(
      new THREE.PlaneGeometry(40, 40),
      // Diffuse only: the mirror underneath provides the reflections, and a glossy response
      // to the spotlights would put a hot spot on the floor.
      new THREE.MeshLambertMaterial({ color: 0x3a3d44, map: concrete, transparent: true, opacity: 0.86 }),
    );
    sheet.rotation.x = -Math.PI / 2;
    sheet.position.y = floorY;
    sheet.receiveShadow = true;
    this.scene.add(sheet);

    // Far wall with a faint wash of light, so the room has depth.
    const wallCanvas = document.createElement('canvas');
    wallCanvas.width = 4;
    wallCanvas.height = 256;
    const g = wallCanvas.getContext('2d');
    const gradient = g.createLinearGradient(0, 0, 0, 256);
    gradient.addColorStop(0, '#020203');
    gradient.addColorStop(0.55, '#07090c');
    gradient.addColorStop(0.9, '#11151b');
    gradient.addColorStop(1, '#0a0c10');
    g.fillStyle = gradient;
    g.fillRect(0, 0, 4, 256);
    const wallTexture = new THREE.CanvasTexture(wallCanvas);
    wallTexture.colorSpace = THREE.SRGBColorSpace;
    const wall = new THREE.Mesh(new THREE.PlaneGeometry(60, 12), new THREE.MeshBasicMaterial({ map: wallTexture, fog: true }));
    wall.position.set(0, floorY + 6, -7);
    this.scene.add(wall);

    // What the metal reflects: a dark studio with a few softboxes.
    const studio = new THREE.Scene();
    studio.background = new THREE.Color(0x020203);
    const box = (w, h, x, y, z, intensity, colour = 0xffffff) => {
      const panel = new THREE.Mesh(new THREE.PlaneGeometry(w, h), new THREE.MeshBasicMaterial({ color: new THREE.Color(colour).multiplyScalar(intensity), side: THREE.DoubleSide }));
      panel.position.set(x, y, z);
      panel.lookAt(0, 0, 0);
      studio.add(panel);
    };
    box(6, 2.2, 0, 6, 1, 7);                 // overhead
    box(1.2, 5, -7, 2, 3, 5, 0xfff0dd);      // warm strip, left
    box(1.0, 5, 7, 2.5, -2, 4, 0xcfe0ff);    // cool strip, right
    box(8, 0.6, 0, 0.6, 8, 1.6);             // low front fill
    const pmrem = new THREE.PMREMGenerator(this.renderer);
    this.scene.environment = pmrem.fromScene(studio, 0.03).texture;
    this.scene.environmentIntensity = 0.38;
    pmrem.dispose();
  }

  #lights(high) {
    const key = new THREE.SpotLight(0xfff2e2, 62, 14, 0.42, 0.85, 1.6);
    key.position.set(-2.4, 3.6, 3.2);
    key.target.position.set(0.1, 0.35, 0);
    key.castShadow = true;
    key.shadow.mapSize.set(high ? 2048 : 1024, high ? 2048 : 1024);
    key.shadow.camera.near = 1.5;
    key.shadow.camera.far = 9;
    key.shadow.bias = -0.0004;
    key.shadow.normalBias = 0.012;
    key.shadow.radius = 5;
    if (!this.off.has('key')) this.scene.add(key, key.target);

    const rim = new THREE.SpotLight(0xa9c4ff, 26, 9, 0.34, 0.9, 1.6);
    rim.position.set(2.6, 2.4, -3.0);
    rim.target.position.set(-0.2, 0.75, 0);
    if (!this.off.has('rim')) this.scene.add(rim, rim.target);

    this.scene.add(new THREE.HemisphereLight(0x8fa3c4, 0x0b0b0d, 0.07));
    this.key = key;

    // Light thrown by the LEDs onto their surroundings: a few lamps that take on the colour
    // of the members near them.
    this.spill = [];
    for (let i = 0; i < (high ? 6 : 3); i++) {
      const lamp = new THREE.PointLight(0x000000, 0, 1.3, 2.0);
      if (!this.off.has('spill')) this.scene.add(lamp);
      this.spill.push(lamp);
    }
  }

  #sparks() {
    const count = 900;
    this.sparkData = {
      count, next: 0,
      position: new Float32Array(count * 3), velocity: new Float32Array(count * 3),
      life: new Float32Array(count), span: new Float32Array(count),
      colour: new Float32Array(count * 3), tint: new Float32Array(count * 3),
    };
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute('position', new THREE.BufferAttribute(this.sparkData.position, 3));
    geometry.setAttribute('color', new THREE.BufferAttribute(this.sparkData.colour, 3));
    const material = new THREE.PointsMaterial({ size: 0.011, sizeAttenuation: true, vertexColors: true, blending: THREE.AdditiveBlending, depthWrite: false, transparent: true, toneMapped: false });
    this.sparkPoints = new THREE.Points(geometry, material);
    this.sparkPoints.frustumCulled = false;
    this.scene.add(this.sparkPoints);
    for (let i = 0; i < count; i++) this.sparkData.position[i * 3 + 1] = -100;
  }

  /** Throw sparks from a point (world coordinates). */
  burst(x, y, z, amount, tint) {
    const d = this.sparkData;
    for (let n = 0; n < amount; n++) {
      const i = d.next;
      d.next = (d.next + 1) % d.count;
      const angle = this.random() * Math.PI * 2;
      const lift = this.random();
      const speed = 0.5 + this.random() * 2.4;
      d.position[i * 3] = x;
      d.position[i * 3 + 1] = y;
      d.position[i * 3 + 2] = z + (this.random() - 0.5) * 0.02;
      d.velocity[i * 3] = Math.cos(angle) * speed * (0.5 + lift * 0.5);
      d.velocity[i * 3 + 1] = Math.sin(angle) * speed * 0.7 + 0.6;
      d.velocity[i * 3 + 2] = (this.random() - 0.5) * speed * 0.9;
      d.span[i] = d.life[i] = 0.35 + this.random() * 0.9;
      d.tint[i * 3] = tint[0];
      d.tint[i * 3 + 1] = tint[1];
      d.tint[i * 3 + 2] = tint[2];
    }
  }

  #stepSparks(dt) {
    const d = this.sparkData;
    const floor = 0.004;
    for (let i = 0; i < d.count; i++) {
      if (d.life[i] <= 0) continue;
      d.life[i] -= dt;
      const p = i * 3;
      d.velocity[p + 1] -= 6.5 * dt;
      d.position[p] += d.velocity[p] * dt;
      d.position[p + 1] += d.velocity[p + 1] * dt;
      d.position[p + 2] += d.velocity[p + 2] * dt;
      if (d.position[p + 1] < floor && Math.abs(d.position[p + 2]) < FLOOR_BOUNCE_DEPTH) {
        d.position[p + 1] = floor;
        d.velocity[p + 1] *= -0.35;
        d.velocity[p] *= 0.6;
        d.velocity[p + 2] *= 0.6;
      }
      if (d.life[i] <= 0) {
        d.position[p + 1] = -100;
        d.colour[p] = d.colour[p + 1] = d.colour[p + 2] = 0;
      } else {
        // Cooling metal: white, then orange, then a dull red as it dies.
        const left = d.life[i] / d.span[i];
        d.colour[p] = d.tint[p] * Math.pow(left, 0.6);
        d.colour[p + 1] = d.tint[p + 1] * Math.pow(left, 1.5);
        d.colour[p + 2] = d.tint[p + 2] * Math.pow(left, 3.0);
      }
    }
    this.sparkPoints.geometry.attributes.position.needsUpdate = true;
    this.sparkPoints.geometry.attributes.color.needsUpdate = true;
  }

  // ---- the sculpture ------------------------------------------------------------------------

  /** (Re)build the sculpture for the truss the firmware currently describes. */
  build(firmware, twin) {
    if (this.sculpture) {
      this.scene.remove(this.sculpture);
      this.sculpture.traverse((object) => {
        if (object.geometry) object.geometry.dispose();
        if (object.userData.ownMaterial) object.material.dispose();
        if (object.userData.ownTexture) object.userData.ownTexture.dispose();
      });
    }
    const root = new THREE.Group();
    this.sculpture = root;
    this.scene.add(root);

    let minX = Infinity, maxX = -Infinity, maxY = -Infinity;
    for (const j of firmware.joints) {
      minX = Math.min(minX, j.x);
      maxX = Math.max(maxX, j.x);
      maxY = Math.max(maxY, j.y);
    }
    this.span = maxX - minX;
    this.height = maxY;
    this.offset = new THREE.Vector3(-(minX + maxX) / 2, PIER_HEIGHT, 0);

    this.memberParts = firmware.members.map((member, index) => this.#member(root, firmware, member, index));
    this.jointParts = firmware.joints.map((joint, index) => this.#joint(root, firmware, joint, index));
    this.hangerParts = firmware.loads.map((load) => this.#hanger(root, load));
    this.weightParts = new Map();
    this.weightGroup = new THREE.Group();
    root.add(this.weightGroup);
    this.splits = firmware.members.map(() => -1);

    // A sensible default view for this size of sculpture.
    const distance = Math.max(2.2, this.span * 1.72 + 0.5);
    this.cameraBase.position.set(this.span * 0.2, PIER_HEIGHT + this.height * 0.3 + 0.12, distance);
    this.cameraBase.target.set(0, PIER_HEIGHT * 0.78, 0);
    this.key.target.position.set(0.1, PIER_HEIGHT * 0.7, 0);
    this.update(firmware, twin, 0);
  }

  /** One member: two halves (so it can break anywhere), each with an LED channel front and back. */
  #member(root, firmware, member, index) {
    const pixels = Math.max(2, member.pixels);
    const data = new Uint8Array(pixels * 4);
    const texture = new THREE.DataTexture(data, pixels, 1, THREE.RGBAFormat);
    texture.magFilter = texture.minFilter = THREE.LinearFilter;  // a diffuser blends neighbours
    texture.colorSpace = THREE.NoColorSpace;                     // PWM duty is already linear light
    texture.needsUpdate = true;
    const stripMaterial = new THREE.MeshStandardMaterial({
      color: 0x2b2e33, metalness: 0.0, roughness: 0.42,
      emissive: 0xffffff, emissiveMap: texture, emissiveIntensity: LED_GAIN,
    });

    const part = { index, texture, data, pixels, halves: [] };
    for (let h = 0; h < 2; h++) {
      const group = new THREE.Group();
      const body = new THREE.Mesh(new RoundedBoxGeometry(1, MEMBER_H, MEMBER_T, 2, 0.0028), this.mat.aluminium);
      body.position.x = 0.5;
      body.castShadow = body.receiveShadow = true;
      group.add(body);

      // LED channel: one quad on the front face and one on the back, sharing the texture.
      const strip = new THREE.BufferGeometry();
      const z = MEMBER_T / 2 + 0.0006;
      const w = STRIP_W / 2;
      strip.setAttribute('position', new THREE.BufferAttribute(new Float32Array([
        0, -w, z, 1, -w, z, 1, w, z, 0, w, z,
        1, -w, -z, 0, -w, -z, 0, w, -z, 1, w, -z]), 3));
      strip.setAttribute('normal', new THREE.BufferAttribute(new Float32Array([
        0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1]), 3));
      strip.setAttribute('uv', new THREE.BufferAttribute(new Float32Array(16), 2));
      strip.setIndex([0, 1, 2, 0, 2, 3, 4, 5, 6, 4, 6, 7]);
      const stripMesh = new THREE.Mesh(strip, stripMaterial);
      if (h === 0) {
        stripMesh.userData.ownMaterial = true;
        stripMesh.userData.ownTexture = texture;
      }
      group.add(stripMesh);
      root.add(group);
      part.halves.push({ group, body, strip, stripMesh });
    }
    return part;
  }

  /** Tell a member's two halves which part of the LED texture each of them shows. */
  #setSplit(index, split) {
    if (this.splits[index] === split) return;
    this.splits[index] = split;
    const part = this.memberParts[index];
    // u along the member from joint a (0) to joint b (1). Half A covers 0..split starting at
    // joint a; half B covers 1..split starting at joint b.
    const ranges = [[0, split], [1, split]];
    for (let h = 0; h < 2; h++) {
      const [from, to] = ranges[h];
      const uv = part.halves[h].strip.attributes.uv;
      // vertex order: front (x0, x1, x1, x0), back (x1, x0, x0, x1)
      const u = [from, to, to, from, to, from, from, to];
      for (let v = 0; v < 8; v++) uv.setXY(v, u[v], 0.5);
      uv.needsUpdate = true;
    }
  }

  /** Gusset plates (shaped to the members that meet here), bolts, and the support if any. */
  #joint(root, firmware, joint, index) {
    const group = new THREE.Group();
    const attached = [];
    firmware.members.forEach((m) => {
      if (m.a !== index && m.b !== index) return;
      const other = firmware.joints[m.a === index ? m.b : m.a];
      const length = Math.hypot(other.x - joint.x, other.y - joint.y);
      attached.push({ x: (other.x - joint.x) / length, y: (other.y - joint.y) / length });
    });

    const outline = [];
    for (const d of attached) {
      const nx = -d.y, ny = d.x;
      for (const side of [-1, 1]) {
        outline.push({ x: d.x * GUSSET_REACH + nx * side * GUSSET_WIDTH / 2, y: d.y * GUSSET_REACH + ny * side * GUSSET_WIDTH / 2 });
        outline.push({ x: nx * side * GUSSET_WIDTH / 2 - d.x * 0.012, y: ny * side * GUSSET_WIDTH / 2 - d.y * 0.012 });
      }
    }
    const shape = roundedPolygon(convexHull(outline), 0.012);
    const plateGeometry = new THREE.ExtrudeGeometry(shape, { depth: PLATE_T, bevelEnabled: true, bevelThickness: 0.0008, bevelSize: 0.0008, bevelSegments: 2, curveSegments: 6 });
    for (const side of [1, -1]) {
      const plate = new THREE.Mesh(plateGeometry, this.mat.steel);
      plate.position.z = side > 0 ? MEMBER_T / 2 + 0.0012 : -(MEMBER_T / 2 + 0.0012 + PLATE_T);
      plate.castShadow = plate.receiveShadow = true;
      group.add(plate);
    }

    // Two bolts through each member end, heads on both faces.
    const head = new THREE.CylinderGeometry(0.0062, 0.0062, 0.0042, 6);
    head.rotateX(Math.PI / 2);
    const washer = new THREE.CylinderGeometry(0.0085, 0.0085, 0.0012, 20);
    washer.rotateX(Math.PI / 2);
    const bolts = new THREE.InstancedMesh(head, this.mat.bolt, attached.length * 4);
    const washers = new THREE.InstancedMesh(washer, this.mat.bolt, attached.length * 4);
    bolts.layers.set(SHARP_LAYER);
    washers.layers.set(SHARP_LAYER);
    const matrix = new THREE.Matrix4();
    let n = 0;
    const face = MEMBER_T / 2 + 0.0012 + PLATE_T;
    for (const d of attached) {
      for (const reach of [0.03, 0.056]) {
        for (const side of [1, -1]) {
          matrix.makeRotationZ(this.random() * Math.PI);
          matrix.setPosition(d.x * reach, d.y * reach, side * (face + 0.0025));
          bolts.setMatrixAt(n, matrix);
          matrix.setPosition(d.x * reach, d.y * reach, side * (face + 0.0006));
          washers.setMatrixAt(n, matrix);
          n++;
        }
      }
    }
    bolts.castShadow = true;
    group.add(bolts, washers);

    let pier = null;
    if (joint.fixity !== 0) pier = this.#pier(root, joint);
    root.add(group);
    return { group, pier };
  }

  /** A pier with a pin (both directions held) or with rollers (free to slide sideways). */
  #pier(root, joint) {
    const pinned = joint.fixity === 3;
    const group = new THREE.Group();
    const steel = this.mat.pier;
    const add = (geometry, material, x, y, z) => {
      const mesh = new THREE.Mesh(geometry, material);
      mesh.position.set(x, y, z);
      mesh.castShadow = mesh.receiveShadow = true;
      group.add(mesh);
      return mesh;
    };
    const capY = PIER_HEIGHT - 0.075;
    add(new RoundedBoxGeometry(0.17, 0.014, 0.15, 2, 0.003), steel, 0, 0.007, 0);                 // base plate
    add(new RoundedBoxGeometry(0.052, capY - 0.014, 0.052, 2, 0.004), steel, 0, (capY + 0.014) / 2, 0);  // column
    add(new RoundedBoxGeometry(0.15, 0.012, 0.09, 2, 0.003), steel, 0, capY + 0.006, 0);          // cap plate
    for (const [bx, bz] of [[-0.065, -0.055], [0.065, -0.055], [-0.065, 0.055], [0.065, 0.055]]) {
      const anchor = add(new THREE.CylinderGeometry(0.007, 0.007, 0.006, 6), this.mat.bolt, bx, 0.017, bz);
      anchor.castShadow = false;
    }

    // Everything above the cap plate moves with the joint.
    const shoe = new THREE.Group();
    const clevisH = 0.075 - 0.012 - (pinned ? 0 : 0.022);
    for (const side of [-1, 1]) {
      const cheek = new THREE.Mesh(new RoundedBoxGeometry(0.07, clevisH + 0.03, 0.006, 2, 0.002), steel);
      cheek.position.set(0, -(clevisH - 0.03) / 2, side * (MEMBER_T / 2 + PLATE_T + 0.008));
      cheek.castShadow = true;
      shoe.add(cheek);
    }
    const pin = new THREE.Mesh(new THREE.CylinderGeometry(0.0075, 0.0075, MEMBER_T + 0.06, 20), this.mat.bolt);
    pin.rotation.x = Math.PI / 2;
    shoe.add(pin);
    const sole = new THREE.Mesh(new RoundedBoxGeometry(0.11, 0.008, 0.075, 2, 0.002), steel);
    sole.position.y = -clevisH - 0.004 + 0.0;
    sole.castShadow = true;
    shoe.add(sole);
    if (!pinned) {
      for (const dx of [-0.032, 0, 0.032]) {
        const roller = new THREE.Mesh(new THREE.CylinderGeometry(0.0095, 0.0095, 0.07, 24), this.mat.bolt);
        roller.rotation.x = Math.PI / 2;
        roller.position.set(dx, -clevisH - 0.0175, 0);
        roller.castShadow = true;
        shoe.add(roller);
      }
    }
    root.add(group, shoe);
    return { group, shoe, pinned, restX: joint.x };
  }

  /** Eye, S-type load cell and hook under a load point. */
  #hanger(root, load) {
    const group = new THREE.Group();
    const add = (geometry, material, y, z = 0) => {
      const mesh = new THREE.Mesh(geometry, material);
      mesh.position.set(0, y, z);
      mesh.castShadow = true;
      group.add(mesh);
      return mesh;
    };
    add(new THREE.CylinderGeometry(0.0032, 0.0032, 0.03, 12), this.mat.bolt, -0.028);
    // The S shape: two flanges joined by a web, with a slot above and below it.
    add(new RoundedBoxGeometry(0.046, 0.013, 0.018, 2, 0.002), this.mat.cell, -0.049);
    add(new RoundedBoxGeometry(0.046, 0.013, 0.018, 2, 0.002), this.mat.cell, -0.089);
    add(new RoundedBoxGeometry(0.014, 0.030, 0.018, 2, 0.002), this.mat.cell, -0.069);
    const left = add(new RoundedBoxGeometry(0.010, 0.022, 0.018, 2, 0.002), this.mat.cell, -0.062);
    left.position.x = -0.018;
    const right = add(new RoundedBoxGeometry(0.010, 0.022, 0.018, 2, 0.002), this.mat.cell, -0.076);
    right.position.x = 0.018;
    add(new THREE.CylinderGeometry(0.0032, 0.0032, 0.018, 12), this.mat.bolt, -0.104);
    const hook = add(new THREE.TorusGeometry(0.011, 0.0032, 10, 24, Math.PI * 1.45), this.mat.bolt, -0.123);
    hook.rotation.z = Math.PI * 0.78;
    // The cell's cable, up to the joint.
    const cable = add(new THREE.CylinderGeometry(0.0018, 0.0018, 0.05, 8), this.mat.rubber, -0.03, 0.011);
    cable.position.x = 0.02;
    cable.rotation.z = 0.35;
    root.add(group);
    return { group, joint: load.joint };
  }

  #weight(pounds) {
    const scale = 0.62 + 0.26 * Math.cbrt(pounds);
    const group = new THREE.Group();
    // Classic knob-top calibration weight, turned from brass.
    const profile = [[0, 0], [0.030, 0], [0.033, 0.004], [0.033, 0.052], [0.030, 0.058], [0.014, 0.062], [0.010, 0.068], [0.010, 0.076], [0.017, 0.080], [0.017, 0.088], [0.012, 0.092], [0, 0.092]]
      .map(([r, y]) => new THREE.Vector2(r, y));
    const body = new THREE.Mesh(new THREE.LatheGeometry(profile, 40), this.mat.brass.clone());
    body.position.y = -0.046;
    body.castShadow = body.receiveShadow = true;
    body.userData.ownMaterial = true;
    const ring = new THREE.Mesh(new THREE.TorusGeometry(0.012, 0.0028, 10, 24), this.mat.bolt.clone());
    ring.position.y = 0.058;
    ring.castShadow = true;
    ring.userData.ownMaterial = true;
    group.add(body, ring);
    group.scale.setScalar(scale);
    const rope = new THREE.Mesh(new THREE.CylinderGeometry(0.0016, 0.0016, 1, 8), this.mat.rubber.clone());
    rope.userData.ownMaterial = true;
    return { group, rope, scale, parts: [body, ring, rope] };
  }

  // ---- per frame ----------------------------------------------------------------------------

  /** Bring the picture in line with the firmware and the twin. */
  update(firmware, twin, dt) {
    this.clock += dt;
    const ox = this.offset.x, oy = this.offset.y;

    // LEDs: copy what the firmware would send to the strip.
    const rgb = firmware.pixels;
    for (const part of this.memberParts) {
      const member = firmware.members[part.index];
      const count = Math.min(part.pixels, member.pixels);
      let src = member.firstPixel * 3;
      for (let i = 0, dst = 0; i < count; i++, dst += 4, src += 3) {
        part.data[dst] = rgb[src];
        part.data[dst + 1] = rgb[src + 1];
        part.data[dst + 2] = rgb[src + 2];
        part.data[dst + 3] = 255;
      }
      part.texture.needsUpdate = true;
    }

    // Members follow their joints; a broken one follows its two free ends.
    for (const part of this.memberParts) {
      const twinMember = twin.members[part.index];
      const { a, b, endA, endB } = twin.halves(part.index);
      this.#setSplit(part.index, twinMember.split);
      const ends = [[a, endA], [b, endB]];
      for (let h = 0; h < 2; h++) {
        const [from, to] = ends[h];
        const dx = to.x - from.x, dy = to.y - from.y;
        const length = Math.hypot(dx, dy);
        const half = part.halves[h];
        const visible = Math.max(0.001, length - END_INSET);
        half.group.position.set(from.x + ox + (dx / (length || 1)) * END_INSET, from.y + oy + (dy / (length || 1)) * END_INSET, 0);
        half.group.rotation.z = Math.atan2(dy, dx);
        half.body.scale.x = visible;
        half.body.position.x = visible / 2;
        half.stripMesh.scale.x = visible;
      }
    }

    for (let j = 0; j < this.jointParts.length; j++) {
      const part = this.jointParts[j];
      const p = twin.joints[j];
      part.group.position.set(p.x + ox, p.y + oy, 0);
      if (part.pier) {
        part.pier.group.position.set(part.pier.restX + ox, 0, 0);
        part.pier.shoe.position.set(p.x + ox, p.y + oy, 0);
      }
    }
    for (const hanger of this.hangerParts) {
      const p = twin.joints[hanger.joint];
      hanger.group.position.set(p.x + ox, p.y + oy, 0);
    }

    this.#weights(twin);
    this.#spill(firmware, twin);
    this.#stepSparks(dt);
  }

  #weights(twin) {
    const seen = new Set();
    for (const w of twin.weights) {
      seen.add(w);
      let part = this.weightParts.get(w);
      if (!part) {
        part = this.#weight(w.pounds);
        this.weightParts.set(w, part);
        this.weightGroup.add(part.group, part.rope);
      }
      const joint = twin.joints[twin.fw.loads[w.load].joint];
      const px = w.particle.x + this.offset.x, py = w.particle.y + this.offset.y;
      // Hangs from the hook (0.123 below the joint); tilts with the rope when it swings.
      const hx = joint.x + this.offset.x, hy = joint.y + this.offset.y - 0.123;
      const tilt = w.state === 'hung' ? Math.atan2(px - hx, hy - py) : 0;
      part.group.position.set(px, py, 0);
      part.group.rotation.z = tilt;
      const topX = px - Math.sin(tilt) * 0.07 * part.scale * -1, topY = py + Math.cos(tilt) * 0.07 * part.scale;
      const ropeLength = Math.hypot(hx - topX, hy - topY);
      part.rope.visible = w.state === 'hung' && ropeLength > 0.004;
      part.rope.position.set((hx + topX) / 2, (hy + topY) / 2, 0);
      part.rope.scale.y = ropeLength;
      part.rope.rotation.z = Math.atan2(hy - topY, hx - topX) - Math.PI / 2;
      for (const mesh of part.parts) {
        mesh.material.transparent = w.opacity < 1;
        mesh.material.opacity = w.opacity;
        mesh.castShadow = w.opacity > 0.5;
      }
    }
    for (const [w, part] of this.weightParts) {
      if (seen.has(w)) continue;
      this.weightGroup.remove(part.group, part.rope);
      this.weightParts.delete(w);
    }
  }

  /** Give each spill lamp the average colour of the members in its stretch of the sculpture. */
  #spill(firmware, twin) {
    const lamps = this.spill.length;
    const sums = this.spill.map(() => [0, 0, 0, 0]);
    const rgb = firmware.pixels;
    for (const member of firmware.members) {
      const a = twin.joints[member.a], b = twin.joints[member.b];
      const x = ((a.x + b.x) / 2 + this.offset.x + this.span / 2) / (this.span || 1);
      const lamp = Math.min(lamps - 1, Math.max(0, Math.floor(x * lamps)));
      let r = 0, g = 0, bl = 0;
      for (let i = 0, p = member.firstPixel * 3; i < member.pixels; i++, p += 3) {
        r += rgb[p]; g += rgb[p + 1]; bl += rgb[p + 2];
      }
      sums[lamp][0] += r; sums[lamp][1] += g; sums[lamp][2] += bl; sums[lamp][3] += member.pixels;
    }
    for (let i = 0; i < lamps; i++) {
      const [r, g, b, n] = sums[i];
      const lamp = this.spill[i];
      lamp.position.set((i + 0.5) / lamps * this.span - this.span / 2, 0.12, 0.05);
      const level = n ? (r + g + b) / (n * 255) : 0;
      if (level < 1e-4) {
        lamp.intensity = 0;
      } else {
        const peak = Math.max(r, g, b);
        lamp.color.setRGB(r / peak, g / peak, b / peak);
        lamp.intensity = level * 2.2;
      }
    }
  }

  /** World position of a point along a member (for sparks and labels). */
  memberPoint(firmware, twin, index, fraction) {
    const m = firmware.members[index];
    const a = twin.joints[m.a], b = twin.joints[m.b];
    return new THREE.Vector3(a.x + (b.x - a.x) * fraction + this.offset.x, a.y + (b.y - a.y) * fraction + this.offset.y, 0);
  }

  /** A point given in the truss's own coordinates, in world space. */
  worldPoint(x, y) { return new THREE.Vector3(x + this.offset.x, y + this.offset.y, 0); }

  jointPoint(twin, index) {
    const p = twin.joints[index];
    return new THREE.Vector3(p.x + this.offset.x, p.y + this.offset.y, 0);
  }

  /** Project a world point to canvas pixels (for the HUD). */
  project(point, width, height) {
    const v = point.clone().project(this.camera);
    return { x: (v.x * 0.5 + 0.5) * width, y: (-v.y * 0.5 + 0.5) * height, visible: v.z < 1 };
  }

  setCamera(position, target, fov) {
    this.cameraBase.position.copy(position);
    this.cameraBase.target.copy(target);
    if (fov && fov !== this.camera.fov) {
      this.camera.fov = fov;
      this.camera.updateProjectionMatrix();
    }
  }

  /**
   * Put the camera where the coming frame will be drawn from. render() does this itself, but
   * anything that projects points onto the screen first (the overlay's tags) needs it done
   * before, or it would use the camera of the frame before.
   */
  aim(shake = 0) {
    const t = this.clock;
    // Camera shake: a few incommensurate sines, so it never repeats visibly.
    this.shakeX = shake * 0.012 * (Math.sin(t * 61) + 0.6 * Math.sin(t * 97 + 1.3));
    this.shakeY = shake * 0.010 * (Math.sin(t * 73 + 0.4) + 0.6 * Math.sin(t * 113));
    if (!this.freeCamera) {
      const { position, target } = this.cameraBase;
      this.camera.position.set(position.x + this.shakeX, position.y + this.shakeY, position.z);
      this.camera.lookAt(target.x + this.shakeX * 0.6, target.y + this.shakeY * 0.6, target.z);
    }
    this.camera.updateMatrixWorld();
  }

  render(shake = 0) {
    this.aim(shake);
    this.finish.uniforms.time.value = this.clock;
    if (this.freeCamera) {
      // Somebody else (orbit controls) owns the camera: shake it and put it back.
      this.camera.position.x += this.shakeX;
      this.camera.position.y += this.shakeY;
      this.composer.render();
      this.camera.position.x -= this.shakeX;
      this.camera.position.y -= this.shakeY;
      return;
    }
    this.composer.render();
  }
}
