// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
//
// The room of the sound, drawn by the TV (OpenGL ES 3) and by the page of the phones (WebGL 2) from this same file. Each
// puts "#version 300 es", the precision and the part that it wants before it: SOLID and SCENE draw what is seen, COVER is
// the whole of a target, STILL and FALLING are the light of the floor and of the walls.
//
// Each speaker gives light as it gives sound, and that light goes across the room as the sound would, slowly enough to be
// seen: what a surface receives now left the speaker a moment ago. The light changes slowly from a place to the next one,
// so that it is worked out for a small map of the floor and the walls (FALLING) and for the corners of the furniture
// (SOLID), never for each pixel. Who stands in the way of whom is only worked out when something is moved (STILL).
const int SPEAKERS = 24;
const int THINGS = 32;
const float FLOOR = 1.0, WALL = 2.0, CLOTH = 3.0, SPEAKER = 4.0, SUB = 5.0, ABOVE = 6.0, SCREEN = 7.0, STEM = 8.0, WOOD = 9.0,
            METAL = 10.0;
const float WAVE = 1.9;   // how fast the light goes, in halves of the room each second
const float KEPT = 1.6;   // seconds that uHeard goes back
const float MOST = 16.0;  // the light that is white in the map

uniform vec2 uRoom;                // half its width and half its depth
uniform float uTall;
uniform vec4 uSource[SPEAKERS];    // where its light leaves from, and how much it gives (0: there is none)
uniform vec4 uFacing[SPEAKERS];    // where it looks, and how it is heard: 0 sound, 1 only the receiver knows, 2 only declared
uniform vec3 uTint[SPEAKERS];
uniform vec3 uWorn;                // the light of the look that is worn, against ours: 1 is the light of Hades
uniform int uCount;
uniform highp sampler2D uHeard;    // the level of each speaker (rows) now and before (columns)
uniform vec4 uScreen;              // the middle of the screen, and half its width
uniform float uScreenTall;         // half its height
uniform vec3 uGlow[3];             // the light of what plays: of its left, of its middle and of its right

float heard(int s, float ago)
{
  return textureLod(uHeard, vec2(clamp(ago / KEPT, 0.0, 1.0), (float(s) + 0.5) / float(SPEAKERS)), 0.0).r;
}

float box2(vec2 p, vec2 half_, float r)
{
  vec2 d = abs(p) - half_ + r;
  return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - r;
}

vec2 around(vec2 p, float turn)
{
  float s = sin(turn), c = cos(turn);
  return vec2(c * p.x - s * p.y, s * p.x + c * p.y);
}

// The light of one speaker
vec3 light(int s, vec3 at, vec3 normal, float rough)
{
  vec3 way = uSource[s].xyz - at;
  float far = length(way);
  way /= max(far, 1e-3);
  float facing = max(dot(-way, uFacing[s].xyz), 0.0);
  float lit = max((dot(normal, way) + rough) / (1.0 + rough), 0.0);
  float spread = 0.16 + 0.84 * facing * facing;
  float level = heard(s, far / WAVE);
  // (a wave is brightest where it begins)
  float front = max(level - heard(s, far / WAVE + 0.075), 0.0);
  vec3 own = uTint[s] * uWorn;
  own = mix(own, vec3(dot(own, vec3(0.26, 0.60, 0.14))), 0.32);
  return own * uSource[s].w * (level * (0.10 + 0.95 * level) + front * 1.7) * lit * spread / (0.05 + far * far * 1.65);
}

// The light of the screen, as from three parts of it
vec3 shine(vec3 at, vec3 normal, float rough)
{
  vec3 sum = vec3(0.0);
  for (int i = 0; i < 3; ++i)
  {
    vec3 way = uScreen.xyz + vec3(float(i - 1) * uScreen.w * 0.62, 0.0, 0.0) - at;
    float far2 = dot(way, way);
    way *= inversesqrt(max(far2, 1e-5));
    float lit = max((dot(normal, way) + rough) / (1.0 + rough), 0.0) * max(way.y, 0.0);
    sum += uGlow[i] * lit / (0.10 + far2 * 2.2);
  }
  return sum;
}

// The map of the floor and of the walls: which part of it has the floor (0), the wall of the screen (1), the one behind
// (2), the left one (3) and the right one (4). What stands near is drawn FINE times as large, for its edges.
const vec2 MAP = vec2(160.0, 96.0);
const vec2 ON_FLOOR = vec2(96.0, 86.0);
const vec2 ON_WALL = vec2(64.0, 24.0);
const float FINE = 2.0;

vec2 mapped(vec3 at, int part, float fine)
{
  vec2 first = vec2(0.0), size = ON_FLOOR * fine, on = at.xy / uRoom * 0.5 + 0.5;
  if (part > 0)
  {
    first = vec2(ON_FLOOR.x, ON_WALL.y * float(part - 1)) * fine;
    size = ON_WALL * fine;
    on = vec2((part < 3 ? at.x / uRoom.x : at.y / uRoom.y) * 0.5 + 0.5, at.z / uTall);
  }
  return (first + 0.5 + clamp(on, 0.0, 1.0) * (size - 1.0)) / (MAP * fine);
}

#ifdef COVER
void main()
{
  gl_Position = vec4(gl_VertexID == 1 ? 3.0 : -1.0, gl_VertexID == 2 ? 3.0 : -1.0, 0.0, 1.0);
}
#endif

#if defined(STILL) || defined(FALLING)
out vec4 oColour;

int placed(float fine, out vec3 at, out vec3 normal)
{
  vec2 p = gl_FragCoord.xy, size = ON_FLOOR * fine, wall = ON_WALL * fine;
  if (p.x < size.x)
  {
    at = vec3((clamp((p - 0.5) / (size - 1.0), 0.0, 1.0) * 2.0 - 1.0) * uRoom, 0.0);
    normal = vec3(0.0, 0.0, 1.0);
    return 0;
  }
  int part = int(p.y / wall.y) + 1;
  vec2 on = (p - 0.5 - vec2(size.x, wall.y * float(part - 1))) / (wall - 1.0);
  float along = on.x * 2.0 - 1.0, side = part == 1 || part == 4 ? 1.0 : -1.0;
  at = part < 3 ? vec3(along * uRoom.x, side * uRoom.y, on.y * uTall) : vec3(side * uRoom.x, along * uRoom.y, on.y * uTall);
  normal = part < 3 ? vec3(0.0, -side, 0.0) : vec3(-side, 0.0, 0.0);
  return part;
}
#endif

#ifdef STILL
uniform vec4 uThing[THINGS];     // what stands in the room: its middle, and half its size
uniform vec4 uThingMore[THINGS]; // its turn, where it begins and where it ends upwards, and which speaker it is
uniform int uThings;
uniform int uLayer;              // of the speakers, four at a time; or -1: what is open around

// How much of the light that leaves from there comes here, past what stands between
float past(vec3 at, vec3 from, int who)
{
  float open = 1.0;
  vec3 way = from - at;
  float far = length(way);
  for (int i = 0; i < uThings; ++i)
  {
    if (int(uThingMore[i].w + 0.5) == who)
      continue;
    vec3 p = vec3(around(at.xy - uThing[i].xy, -uThingMore[i].x), at.z - (uThingMore[i].y + uThingMore[i].z) * 0.5);
    vec3 d = vec3(around(way.xy, -uThingMore[i].x), way.z);
    d += vec3(equal(d, vec3(0.0))) * 1e-5;
    vec3 size = vec3(uThing[i].zw, (uThingMore[i].z - uThingMore[i].y) * 0.5);
    vec3 a = (-size * sign(d) - p) / d, b = (size * sign(d) - p) / d;
    float first = max(max(a.x, a.y), max(a.z, 0.0)), last = min(min(b.x, b.y), min(b.z, 1.0));
    // (a speaker is no point: the further what is in the way, the softer its edge)
    float soft = 0.03 + 0.16 * clamp(first, 0.0, 1.0);
    open *= 1.0 - 0.82 * smoothstep(-soft * 0.35, soft, (last - first) * far);
  }
  return open;
}

// The same for a whole texel, and from the whole of a speaker: with one point of each, the edge of a shadow that goes
// across the floor would be a stair of texels
float around_(vec3 at, vec3 normal, vec3 from, int who)
{
  vec3 along = normal.z > 0.5 ? vec3(1.0, 0.0, 0.0) : vec3(abs(normal.yx), 0.0);
  vec3 up = normal.z > 0.5 ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0);
  vec2 texel = 2.0 * uRoom / (ON_FLOOR - 1.0);
  float open = 0.0;
  for (int k = 0; k < 9; ++k)
  {
    vec2 o = vec2(float(k % 3), float(k / 3)) - 1.0, much = 2.0 - abs(o);
    open += past(at + (along * o.x + up * o.y) * texel.x, from + vec3(o.y, -o.x, o.y) * 0.025, who) * much.x * much.y;
  }
  return open / 16.0;
}

// How much of the light from everywhere is kept by what stands near
float near_(vec3 at, vec3 normal)
{
  float open = 1.0;
  if (normal.z > 0.5)
    for (int i = 0; i < uThings; ++i)
    {
      vec2 p = around(at.xy - uThing[i].xy, -uThingMore[i].x);
      float d = max(box2(p, uThing[i].zw, 0.02), 0.0), high = uThingMore[i].y;
      open *= 1.0 - 0.78 * exp(-d * d / (0.0016 + high * 0.03) - d * 7.0) / (1.0 + high * 9.0);
    }
  // (the corners of the room)
  vec2 edge = uRoom - abs(at.xy);
  open *= 1.0 - 0.36 * (normal.z > 0.5 ? exp(-min(edge.x, edge.y) * 9.0) : exp(-at.z * 9.0));
  if (normal.z < 0.5)
    open *= 1.0 - 0.30 * exp(-(abs(normal.y) > 0.5 ? edge.x : edge.y) * 9.0);
  return open;
}

void main()
{
  vec3 at, normal;
  placed(uLayer < 0 ? FINE : 1.0, at, normal);
  if (uLayer < 0)
  {
    oColour = vec4(near_(at, normal));
    return;
  }
  vec4 open = vec4(1.0);
  for (int i = 0; i < 4; ++i)
  {
    int s = uLayer * 4 + i;
    if (s < uCount && uSource[s].w > 0.0)
      open[i] = around_(at + normal * 0.004, normal, uSource[s].xyz, s);
  }
  oColour = open;
}
#endif

#ifdef FALLING
uniform highp sampler2DArray uStill; // what STILL left of each speaker

void main()
{
  vec3 at, normal;
  int part = placed(1.0, at, normal);
  ivec2 p = ivec2(gl_FragCoord.xy);
  vec3 lights = vec3(0.0);
  vec4 open = vec4(1.0);
  for (int s = 0; s < uCount; ++s)
  {
    if ((s & 3) == 0)
      open = texelFetch(uStill, ivec3(p, s >> 2), 0);
    if (uSource[s].w > 0.0)
      lights += light(s, at, normal, part == 0 ? 0.12 : 0.18) * open[s & 3];
  }
  vec3 falling;
  if (part == 0)
    falling = vec3(0.17, 0.175, 0.19) + lights * 2.1 + shine(at, normal, 0.10) * 0.62;
  else
  {
    falling = vec3(0.15, 0.155, 0.17) + lights * 1.7 + shine(at, normal, 0.0) * 0.30;
    // (the screen gives light to the wall around it)
    if (part == 1)
    {
      float near = length(max(abs(at.xz - uScreen.xz) - vec2(uScreen.w, uScreenTall), 0.0));
      falling += mix(uGlow[0], uGlow[2], clamp((at.x - uScreen.x) / uScreen.w * 0.5 + 0.5, 0.0, 1.0)) * 0.52 * exp(-near * 6.0);
    }
  }
  oColour = vec4(sqrt(min(falling / MOST, 1.0)), 1.0);
}
#endif

#ifdef SOLID
layout(location = 0) in vec3 aSide;   // which corner of the box, -1 or 1 in each axis
layout(location = 1) in vec3 aNormal; // of a sphere there
layout(location = 2) in vec4 iAt;     // the middle of the box, and how round
layout(location = 3) in vec4 iHalf;   // half of its size, and what it is made of
layout(location = 4) in vec4 iTurn;   // around the vertical, how far down it looks, which speaker, and a free one

uniform mat4 uSee;
uniform float uMirror; // 1: as the floor reflects it

centroid out vec3 vAt;
centroid out vec3 vNormal;
centroid out vec3 vIn;     // from the middle of the box, before it is turned
centroid out vec3 vInNormal;
centroid out vec3 vFalling;
flat out vec4 vHalf;
flat out vec4 vTurn;

vec3 turned(vec3 v)
{
  v.yz = around(v.yz, iTurn.y);
  v.xy = around(v.xy, iTurn.x);
  return v;
}

void main()
{
  vec3 inside = aSide * (iHalf.xyz - iAt.w) + aNormal * iAt.w;
  vIn = inside;
  vInNormal = aNormal;
  vHalf = iHalf;
  vTurn = iTurn;
  vAt = iAt.xyz + turned(inside);
  vNormal = turned(aNormal);
  vFalling = vec3(0.0);
  float made = floor(iHalf.w + 0.5);
  if (made >= CLOTH && made != SCREEN && made != STEM)
  {
    for (int s = 0; s < uCount; ++s)
      if (uSource[s].w > 0.0)
        vFalling += light(s, vAt, vNormal, 0.35);
    vFalling = vFalling * (made == CLOTH ? 1.7 : 1.1) + shine(vAt, vNormal, 0.25) * 1.15;
  }
  vec3 seen = uMirror > 0.5 ? vec3(vAt.xy, -vAt.z) : vAt;
  gl_Position = uSee * vec4(seen, 1.0);
}
#endif

#ifdef SCENE
uniform vec3 uEye;
uniform sampler2D uFalling;        // what FALLING left
uniform sampler2D uOpen;           // what STILL left of what stands near
uniform sampler2D uPicture;        // what plays, small
uniform vec4 uListener;            // where somebody listens (x, y), where the sound comes from (x, y)
uniform vec4 uChosen;              // the speaker that is chosen, or -1; where it is, and how much of it is seen
uniform float uMirror;
uniform float uTime;
uniform float uFade;
uniform float uLamp;               // the light of the room itself, for one that is looked at while nothing sounds: 0 there is none

centroid in vec3 vAt;
centroid in vec3 vNormal;
centroid in vec3 vIn;
centroid in vec3 vInNormal;
centroid in vec3 vFalling;
flat in vec4 vHalf;
flat in vec4 vTurn;
out vec4 oColour;

const vec3 PAPER = vec3(0.95, 0.93, 0.88);
const float RIM = 0.49; // of the carpet under who listens (room3d.js, HadesSoundRoom.h)

float noise(vec2 p) // for the last bit of the eight, so that no band is seen in the dark
{
  vec3 q = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
  q += dot(q, q.yzx + 33.33);
  return fract((q.x + q.y) * q.z);
}

float smooth_(vec2 p)
{
  vec2 i = floor(p), f = p - i;
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(noise(i), noise(i + vec2(1.0, 0.0)), f.x), mix(noise(i + vec2(0.0, 1.0)), noise(i + vec2(1.0, 1.0)), f.x), f.y);
}

// How much of a detail so fine is seen here: none where it is under two pixels
float fine_(float size) { return smoothstep(0.55, 0.18, size); }

// The grain of a board, along x: from 0 to 1. px: how much of the room a pixel is there
float grain(vec2 p, float who, float px)
{
  vec2 q = p * vec2(5.0, 74.0) + who * vec2(17.3, 41.7);
  float rings = sin((p.y * 26.0 + smooth_(p * vec2(2.4, 9.0) + who * 7.0) * 3.4 + who * 19.0) * 3.1416) * fine_(px * 13.0);
  float pores = mix(0.5, smooth_(q) * 0.6 + smooth_(q * vec2(2.1, 2.3)) * 0.4, fine_(px * 74.0));
  return clamp(0.5 + rings * 0.17 + (pores - 0.5) * 0.75, 0.0, 1.0);
}
vec3 ash(vec2 p, float who, float px) // wood, stained black
{
  return mix(vec3(0.0074, 0.0074, 0.0077), vec3(0.0212, 0.0209, 0.0210), grain(p, who, px)) * (0.84 + 0.32 * noise(vec2(who, 5.0)));
}

vec3 falling(vec3 at, int part)
{
  vec3 light = texture(uFalling, mapped(at, part, 1.0)).rgb;
  return light * light * MOST * texture(uOpen, mapped(at, part, FINE)).r;
}

vec3 shown(vec3 light)
{
  light = max(light, 0.0);
  light = (light * (2.51 * light + 0.03)) / (light * (2.43 * light + 0.59) + 0.14);
  return pow(clamp(light, 0.0, 1.0), vec3(1.0 / 2.2));
}

// A driver of a speaker: a ring of metal, the roll around the cone, the cone, and its cap, each lit as it bends; and the light
// in it. p from its middle, r its radius, both in the front
vec4 driver(vec2 p, float r, float level, vec3 tint, float kind)
{
  float d = length(p), soft = max(fwidth(d), 1e-4), t = d / r;
  float in_ = smoothstep(r + soft, r - soft, d), thin = soft / r;
  vec2 out_ = p / max(d, 1e-4);
  const vec3 FROM = vec3(-0.42, 0.72, 0.55);
  float cap = smoothstep(0.32 + thin, 0.32 - thin, t), roll = smoothstep(0.74 - thin, 0.74 + thin, t) * smoothstep(0.90 + thin, 0.90 - thin, t);
  float ring = smoothstep(0.90 - thin, 0.90 + thin, t);
  float bend = mix(-0.85, t / 0.32 * 1.1, cap);
  bend = mix(bend, (t - 0.82) / 0.08 * 1.5, roll);
  vec3 n = normalize(vec3(out_ * bend, 1.0));
  float lit = max(dot(n, FROM), 0.0), glint = pow(max(dot(n, normalize(FROM + vec3(0.0, 0.0, 1.0))), 0.0), 26.0);
  vec3 all = vec3(0.0105, 0.0108, 0.0120) * (0.35 + 1.5 * lit) * (1.0 - 0.45 * smoothstep(0.50, 0.33, t) * (1.0 - cap));
  all = mix(all, vec3(0.0070) * (0.4 + 1.8 * lit) + vec3(0.030) * glint, roll);
  all = mix(all, vec3(0.034, 0.034, 0.035) * (0.35 + 1.4 * lit) + vec3(0.19, 0.19, 0.19) * glint, cap);
  // (turned metal: two bright places, across from one another)
  float turn = abs(dot(out_, normalize(FROM.xy)));
  all = mix(all, vec3(0.108, 0.107, 0.106) * (0.16 + 1.35 * pow(turn, 5.0)), ring);
  float glow = kind > 0.5 ? 0.0 : level;
  all += tint * glow * glow * ((0.75 * exp(-t * t * 4.0) + 0.16) * (0.30 + 1.1 * lit) * (1.0 - 0.75 * roll) * (1.0 - 0.80 * ring) + 0.55 * cap * (0.4 + lit) + 0.40 * ring);
  if (kind > 0.5)
    all += tint * ring * (kind > 1.5 ? 0.10 : 0.62);
  // (a little shade where it goes into the wood)
  return vec4(all * (1.0 - 0.5 * smoothstep(0.97, 1.0, t)), in_);
}

vec3 front(float made, int who, float level, vec3 tint, float kind, vec3 light)
{
  vec2 on = vec2(-vIn.x, vIn.z);
  vec4 one, two;
  if (made != SPEAKER)
  {
    one = driver(on, min(vHalf.x, vHalf.z) * (made == SUB ? 0.80 : 0.84), level, tint, kind);
    return mix(light, one.rgb, one.a);
  }
  float r = min(vHalf.x, vHalf.z) * 0.72;
  if (vHalf.x > vHalf.z * 1.3) // lying: the centre
  {
    one = driver(vec2(abs(on.x) - vHalf.x * 0.58, on.y), vHalf.z * 0.70, level, tint, kind);
    two = driver(on, vHalf.z * 0.34, level, tint, kind);
  }
  else if (vHalf.z > vHalf.x * 2.4) // standing: one of the front
  {
    float up = on.y - vHalf.z * 0.215;
    one = driver(vec2(on.x, abs(up) - vHalf.z * 0.185), r, level, tint, kind);
    two = driver(on - vec2(0.0, vHalf.z * 0.70), r * 0.46, level, tint, kind);
  }
  else
  {
    one = driver(on + vec2(0.0, vHalf.z * 0.24), r, level, tint, kind);
    two = driver(on - vec2(0.0, vHalf.z * 0.56), r * 0.46, level, tint, kind);
  }
  one = mix(one, two, two.a);
  return mix(light, one.rgb, one.a);
}

void main()
{
  float made = floor(vHalf.w + 0.5);
  vec3 normal = normalize(vNormal), at = vAt, see = normalize(uEye - vAt);
  vec3 light;
  float alpha = 1.0;
  int who = int(vTurn.z + 0.5);

  if (made == FLOOR)
  {
    float d = box2(at.xy, uRoom, 0.05), soft = max(fwidth(d), 1e-4);
    alpha = smoothstep(soft, -soft, d);
    // (stone, in large slabs with hardly a joint; and a round carpet under who listens)
    const vec2 SLAB = vec2(0.56, 0.50);
    float px = max(length(dFdx(at)), length(dFdy(at)));
    vec2 on_ = at.xy / SLAB, slab = floor(on_), in1 = (0.5 - abs(fract(on_) - 0.5)) * SLAB;
    float g = smooth_(at.xy * 3.1 + slab * 5.0) * 0.55 + smooth_(at.xy * 8.3 + slab * 9.0) * 0.30 + smooth_(at.xy * 27.0) * 0.15;
    float joint = smoothstep(0.0016 + px * 0.7, 0.0004, min(in1.x, in1.y)) * smoothstep(0.014, 0.003, px);
    vec3 base = vec3(0.0186, 0.0187, 0.0194) * (0.84 + 0.30 * g) * (0.97 + 0.06 * noise(slab)) * (1.0 - 0.42 * joint);
    vec2 from = at.xy - uListener.xy;
    float r = length(from), thin = max(fwidth(r), 1e-4), on = smoothstep(thin, -thin, r - RIM);
    // (wool, a little higher and a little lower)
    float tuft = mix(0.5, smooth_(at.xy * 240.0), fine_(px * 240.0));
    vec3 wool = vec3(0.0262, 0.0263, 0.0270) * (1.0 + 0.30 * (tuft - 0.5));
    base = mix(base * (1.0 - 0.45 * smoothstep(0.035, 0.0, r - RIM)), wool * (1.0 - 0.35 * smoothstep(0.022, 0.0, RIM - r)), on);
    vec3 all = falling(at, 0) + vec3(0.62, 0.575, 0.52) * uLamp * (0.10 + 1.25 * exp(-dot(from, from) * 1.7));
    light = base * all * 3.0;
    // (what plays, seen in the stone: soft, and the more the lower one looks)
    vec3 back = vec3(-see.xy, see.z);
    float to = (uScreen.y - at.y) / max(back.y, 1e-3);
    vec2 there = vec2(at.x + back.x * to - uScreen.x, back.z * to - uScreen.z);
    float blur = 0.05 + 0.16 * to;
    float in_ = smoothstep(blur, -blur, abs(there.x) - uScreen.w) * smoothstep(blur, -blur, abs(there.y) - uScreenTall) * step(0.0, back.y);
    float grazing = pow(1.0 - max(see.z, 0.0), 3.0);
    vec3 film = mix(mix(uGlow[0], uGlow[1], clamp(there.x / uScreen.w + 1.0, 0.0, 1.0)), uGlow[2], clamp(there.x / uScreen.w, 0.0, 1.0));
    light += film * in_ * (0.050 + 0.80 * grazing) * (0.85 + 0.3 * g) * (1.0 - 0.94 * on) * texture(uOpen, mapped(at, 0, FINE)).r;
    light += vec3(0.030, 0.0303, 0.033) * smoothstep(0.016, 0.0, -d);
    // the edge of the carpet: a thin ring, and light around it from the side that the sound comes from, as around the sun
    // when it is covered
    float some = length(uListener.zw);
    vec2 towards = some > 1e-3 ? uListener.zw / some : vec2(0.0, 1.0);
    float along = 0.5 + 0.5 * dot(from / max(r, 1e-4), towards), out_ = r - RIM;
    float ring = smoothstep(thin * 1.4 + 0.0030, thin * 0.2 + 0.0012, abs(out_));
    light += PAPER * ring * (0.09 + 0.80 * some * along * along * along);
    light += vec3(1.0, 0.84, 0.62) * uWorn * some * along * along * along * along * exp(-abs(out_) * (out_ > 0.0 ? 17.0 : 60.0)) * 0.24;
    // the way to the speaker that is chosen, from there: brighter the nearer it is to it
    if (uChosen.x > -0.5)
    {
      vec2 way = uChosen.yz - uListener.xy;
      float far = length(way), t = dot(from, way) / max(far, 1e-3), off = abs(from.x * way.y - from.y * way.x) / max(far, 1e-3);
      float first = RIM + 0.02, last = far - 0.20, part = clamp((t - first) / max(last - first, 1e-3), 0.0, 1.0);
      float line = smoothstep(thin * 1.2 + 0.0016, thin * 0.2 + 0.0008, off) * step(first, t) * step(t, last);
      light += vec3(1.0, 0.88, 0.70) * uChosen.w * line * (0.10 + 0.50 * part * part);
    }
    // (it lets a little of its mirror through)
    float slant = 1.0 - max(see.z, 0.0);
    alpha *= mix(0.84 - 0.34 * slant * slant * slant, 0.985, on);
  }
  else if (made == WALL)
  {
    // (seen from inside, and fading out upwards: a room that is cut to be looked into)
    int part = normal.y < -0.5 ? 1 : normal.y > 0.5 ? 2 : normal.x > 0.5 ? 3 : 4;
    vec3 stuff;
    if (part == 1)
    {
      const float STEP = 0.028;
      float size = max(length(dFdx(at)), length(dFdy(at))), x = at.x / STEP, px = size / STEP, which = floor(x), on = abs(fract(x) - 0.5);
      float open_ = smoothstep(0.33 - px * 0.5 - 0.01, 0.33 + px * 0.5 + 0.01, on), round_ = smoothstep(0.33, 0.20, on);
      vec3 slat = ash(vec2(at.z, (fract(x) - 0.5) * STEP), which * 0.73, size) * (0.55 + 0.45 * round_);
      stuff = mix(mix(slat, vec3(0.0030), open_), vec3(0.0090, 0.0090, 0.0092), smoothstep(0.35, 0.9, px));
    }
    else
    {
      // (smooth, in tall panels with hardly a joint, and a shade where it comes to the floor)
      float along = part < 3 ? at.x : at.y, wide = part < 3 ? 0.56 : 0.50, to = (0.5 - abs(fract(along / wide + 0.5) - 0.5)) * wide;
      float px = max(length(dFdx(at)), length(dFdy(at)));
      stuff = vec3(0.0146, 0.0147, 0.0153) * (0.95 + 0.10 * smooth_(vec2(along, at.z) * 4.0 + float(part) * 7.0));
      stuff *= 1.0 - 0.45 * smoothstep(0.0018 + px * 0.7, 0.0004, to) * smoothstep(0.014, 0.003, px);
      stuff *= 1.0 - 0.80 * smoothstep(0.016 + px, 0.014, at.z);
    }
    light = stuff * falling(at, part) * 3.0;
    float edge = smoothstep(uRoom.x, uRoom.x - 0.05, abs(part < 3 ? at.x : at.y * uRoom.x / uRoom.y));
    alpha = (1.0 - smoothstep(0.52, 1.0, clamp(at.z / uTall, 0.0, 1.0))) * mix(0.75, 1.0, edge) * vTurn.w;
  }
  else if (made == SCREEN)
  {
    light = vec3(0.0085) * (0.7 + 0.6 * max(normal.z, 0.0));
    if (vInNormal.y < -0.7)
    {
      // (behind: a flat back, and what is thicker below)
      float d = box2(vIn.xz + vec2(0.0, 0.075), vec2(vHalf.x * 0.66, vHalf.z * 0.58), 0.02), px = max(length(dFdx(vIn)), length(dFdy(vIn)));
      light *= 1.0 + 0.45 * smoothstep(px, -px, d) + 1.3 * smoothstep(px + 0.004, 0.0, abs(d + 0.002)) * smoothstep(-0.10, 0.20, vIn.z);
    }
    else if (vInNormal.y > 0.7)
    {
      vec2 on = vec2(-vIn.x / vHalf.x, vIn.z / vHalf.z) * 0.5 + 0.5;
      vec3 film = pow(texture(uPicture, vec2(on.x, 1.0 - on.y)).rgb, vec3(2.2));
      float edge = box2(vIn.xz, vHalf.xz - 0.006, 0.012), soft = max(fwidth(edge), 1e-4);
      light = mix(vec3(0.006), film * 0.95 + 0.002, smoothstep(soft, -soft, edge));
    }
  }
  else if (made == STEM)
  {
    alpha = 0.40 * smoothstep(0.0, 0.2, at.z / uTall);
    light = vec3(0.13, 0.133, 0.145) + uTint[who] * uWorn * heard(who, 0.0) * 0.35 * float(uFacing[who].w < 0.5);
  }
  else
  {
    bool speaker = made == SPEAKER || made == SUB || made == ABOVE, cloth = made == CLOTH;
    vec3 flat0 = abs(vInNormal);
    float side = max(flat0.x, max(flat0.y, flat0.z));
    vec3 base = vec3(0.0165, 0.0168, 0.0185);
    float sheen = 0.055, tight = 48.0;
    // (seen from the front, a board of a speaker stands; that of the piece under the screen lies)
    vec2 across_ = flat0.x > 0.7 ? vIn.yz : flat0.z > 0.7 ? vIn.xy : vIn.xz;
    float px = max(length(dFdx(vIn)), length(dFdy(vIn)));
    if (cloth)
    {
      vec2 p = across_ * 300.0;
      float knot = mix(0.5, smooth_(p) * 0.6 + smooth_(p * 0.43 + 7.0) * 0.4, fine_(px * 260.0));
      // (a cushion darker than the rest, or the sofa itself)
      base = (vTurn.w > 0.5 ? vec3(0.0125, 0.0126, 0.0132) : vec3(0.0500, 0.0500, 0.0508)) * (0.91 + 0.18 * knot);
      // (a seam goes along each edge)
      float seam = smoothstep(0.045, 0.0, abs(side - 0.90));
      base *= 1.0 - 0.22 * seam;
      sheen = 0.020; tight = 6.0;
    }
    else if (made == WOOD)
    {
      base = ash(across_, 3.0 + floor(vInNormal.z * 2.0), px) * 1.10;
      // (three doors)
      if (flat0.y > 0.8)
      {
        float door = abs(fract(vIn.x / vHalf.x * 1.5) - 0.5), wide = px / vHalf.x * 1.5;
        base *= 1.0 - 0.80 * smoothstep(0.5 - 0.006 - wide, 0.5 - 0.002, door);
      }
    }
    else if (speaker && (made == ABOVE ? vInNormal.y < -0.8 : flat0.x > 0.35))
    {
      // (the sides of one that stands; and of one that hangs, what is seen from above, in a frame)
      base = made == ABOVE ? ash(vIn.xz, float(who) + 2.0, px) : ash(vIn.zy, float(who) + 2.0, px);
      base *= 1.15;
      if (made == ABOVE)
        base = mix(base, vec3(0.0165, 0.0168, 0.0185), smoothstep(-px, px, box2(vIn.xz, vHalf.xz - 0.014, 0.008)));
      sheen = 0.075; tight = 60.0;
    }
    else if (speaker && vInNormal.y < -0.8 && vHalf.x < vHalf.z * 1.3)
    {
      // (behind: the mouth of its port)
      vec2 p = vIn.xz;
      float r = min(vHalf.x, vHalf.z), port = length(p - vec2(0.0, vHalf.z * 0.42)) - r * 0.36;
      base = mix(base, vec3(0.0012), smoothstep(px, -px, port));
      base = mix(base, vec3(0.0420, 0.0400, 0.0380), smoothstep(px, -px, abs(port - 0.004) - 0.0022));
    }
    else if (made == METAL)
    {
      base = vec3(0.0290, 0.0290, 0.0296);
      sheen = 0.16; tight = 22.0;
    }
    float kind = speaker ? uFacing[who].w : 0.0;
    vec3 tint = speaker ? uTint[who] * uWorn : vec3(1.0);
    float level = speaker ? heard(who, 0.0) : 0.0;
    float sky = 0.5 + 0.5 * normal.z;
    vec3 sum = vec3(0.13, 0.135, 0.15) * (0.45 + 1.35 * sky) + vFalling;
    // a light from high on the left, so that the edges are seen
    const vec3 KEY = vec3(-0.40, -0.31, 0.86);
    sum += vec3(0.62, 0.63, 0.67) * max(dot(normal, KEY), 0.0) + vec3(0.62, 0.59, 0.55) * uLamp * (0.25 + 1.5 * max(normal.z, 0.0));
    light = base * sum * 1.55 * (0.42 + 0.58 * smoothstep(0.0, 0.18, at.z));
    // the edge towards whoever looks
    float rim = pow(1.0 - max(dot(normal, see), 0.0), 3.0);
    light += vec3(0.066, 0.067, 0.072) * rim * (0.30 + 0.70 * sky) * (cloth ? 1.25 : 1.0);
    float glint = max(dot(normal, normalize(KEY + see)), 0.0);
    light += sheen * pow(glint, tight);
    if (speaker && vInNormal.y > 0.8)
      light = front(made, who, level, tint, kind, light);
    if (speaker)
    {
      // (its edges: lit by its sound; by themselves where only the receiver knows it; and one only declared is hardly there)
      vec3 flat_ = abs(vInNormal);
      // (around its front, and no more)
      float edge = smoothstep(0.965, 0.90, max(flat_.x, max(flat_.y, flat_.z))) * smoothstep(0.30, 0.55, vInNormal.y);
      float own = made == ABOVE ? 1.0 : 0.11;
      light += tint * edge * (kind < 0.5 ? level * level * own : kind < 1.5 ? 0.20 : 0.0);
      if (kind > 1.5)
        alpha = 0.38;
    }
    if (speaker && abs(uChosen.x - float(who)) < 0.5)
      light = mix(light, (light + 0.012) * vec3(2.9, 2.0, 1.1) + vec3(1.0, 0.80, 0.54) * (0.02 + 0.22 * rim), uChosen.w);
  }
  if (uMirror > 0.5)
  {
    // (only what is near the floor is seen in it)
    if (vAt.z < 0.0)
      discard;
    vec2 on = uEye.xy + (vAt.xy - uEye.xy) * uEye.z / (uEye.z + vAt.z);
    alpha *= exp(-vAt.z * (made == CLOTH ? 15.0 : 6.5)) * smoothstep(0.0, -0.05, box2(on, uRoom, 0.05));
  }
  vec3 colour = shown(light * 1.66);
  colour += (noise(gl_FragCoord.xy + fract(uTime) * 61.0) + noise(gl_FragCoord.yx + 17.0 + fract(uTime) * 37.0) - 1.0) / 255.0;
  alpha *= uFade;
  oColour = vec4(clamp(colour, 0.0, 1.0) * alpha, alpha);
}
#endif
