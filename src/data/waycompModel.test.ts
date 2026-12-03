import test from 'node:test';
import assert from 'node:assert/strict';
import {
  ARCHITECTURE_NODES,
  COMPOSITOR_MATRIX,
  HARDWARE_PROFILES,
  WAYLAND_PROTOCOLS,
  evaluateGraphicsPipeline,
} from './waycompModel';

test('Redmi K20 Pro proot GPU path incurs 0 CPU copies and 1 GPU blit copy', () => {
  const k20 = HARDWARE_PROFILES.find((p) => p.id === 'k20pro-android10');
  assert.ok(k20);
  const res = evaluateGraphicsPipeline(k20, {
    profileId: k20.id,
    prootEnabled: true,
    dmabufEnabled: true,
    explicitSyncEnabled: true,
    allowShmFallback: true,
    allowSoftwareRenderer: false,
    damageOptimization: true,
  });
  assert.equal(res.status, 'hardware-gpu-blit');
  assert.equal(res.cpuCopiesPerFrame, 0);
  assert.equal(res.gpuCopiesPerFrame, 1);
});

test('Direct Termux native AHB path achieves 0 CPU copies and 0 GPU copies', () => {
  const k20 = HARDWARE_PROFILES.find((p) => p.id === 'k20pro-android10');
  assert.ok(k20);
  const res = evaluateGraphicsPipeline(k20, {
    profileId: k20.id,
    prootEnabled: false,
    dmabufEnabled: true,
    explicitSyncEnabled: true,
    allowShmFallback: true,
    allowSoftwareRenderer: false,
    damageOptimization: true,
  });
  assert.equal(res.status, 'hardware-zero-copy');
  assert.equal(res.cpuCopiesPerFrame, 0);
  assert.equal(res.gpuCopiesPerFrame, 0);
});

test('Restricted GPU profile refuses silent llvmpipe fallback by default', () => {
  const restricted = HARDWARE_PROFILES.find((p) => p.id === 'restricted-no-gpu');
  assert.ok(restricted);
  const blocked = evaluateGraphicsPipeline(restricted, {
    profileId: restricted.id,
    prootEnabled: true,
    dmabufEnabled: true,
    explicitSyncEnabled: true,
    allowShmFallback: true,
    allowSoftwareRenderer: false,
    damageOptimization: true,
  });
  assert.equal(blocked.status, 'blocked-no-gpu');

  const explicitSw = evaluateGraphicsPipeline(restricted, {
    profileId: restricted.id,
    prootEnabled: true,
    dmabufEnabled: true,
    explicitSyncEnabled: true,
    allowShmFallback: true,
    allowSoftwareRenderer: true,
    damageOptimization: true,
  });
  assert.equal(explicitSw.status, 'software-explicit');
});

test('Architecture, protocol, and compositor matrices cover all required targets', () => {
  assert.equal(ARCHITECTURE_NODES.length, 4);
  const names = COMPOSITOR_MATRIX.map((c) => c.name);
  for (const required of ['Labwc', 'Sway', 'SwayFX', 'Wayfire', 'Hyprland']) {
    assert.ok(names.includes(required), `Missing compositor ${required}`);
  }
  assert.ok(WAYLAND_PROTOCOLS.some((p) => p.name === 'zwp_linux_dmabuf_v1' && p.scope === 'parent-host'));
  assert.ok(WAYLAND_PROTOCOLS.some((p) => p.name === 'zwlr_layer_shell_v1' && p.scope === 'nested-client'));
});
