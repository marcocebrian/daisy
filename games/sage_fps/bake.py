"""The code edits of the SAGE FPS patch, written into the exe file instead of into memory at run time.

Each edit is a port of one code write in upstream/game_patches.c (install_*) or upstream/runtime.c
(install_bootstrap_hooks), in the same order, with the same expected bytes (`old`, checked against the file) and the
same replacement (`new`) pointing at the hook code linked into .sagefx/.sagefd. At run time the upstream installer
runs as usual and finds every one of these sites already holding its replacement (SAGE_DAISY in game_patches.c);
a site it would write but the bake missed is refused there (i686/daisy_glue.c), leaving the game at stock 30 fps."""
import struct
from collections import namedtuple
import coff_link
import pe_sections

Edit = namedtuple('Edit', 'name rva old new')
NOP = 0x90


def plan_edits(layout, pe, sym):
    base = pe_sections.image_base(pe)
    L = layout
    va = lambda rva: base + rva
    def hook(name):
        v = coff_link.find(sym, name)
        if v is None: raise KeyError(name)
        return v
    rel = lambda next_rva, target: struct.pack('<i', target - va(next_rva))
    u32 = lambda v: struct.pack('<I', v & 0xffffffff)
    pad = lambda b, n: bytes(b) + bytes([NOP]) * (n - len(b))
    out = []
    def add(name, rva, old, new):
        assert len(old) == len(new), name
        out.append(Edit(name, rva, bytes(old), bytes(new)))
    def branch(name, site, opcode, target):
        ins, tgt = L[site + '.instruction'], L[site + '.target']
        add(name, ins, bytes([opcode]) + rel(ins + 5, va(tgt)), bytes([opcode]) + rel(ins + 5, target))
    def pointer(name, rva, old_target, new_target):
        add(name, rva, u32(old_target), u32(new_target))

    # runtime.c install_bootstrap_hooks
    cfg = 'runtime_config_noarg_hook' if L['bootstrap.runtime_config_hook_kind'] == 1 else 'runtime_config_thiscall_hook'
    branch('runtime-config call', 'bootstrap.runtime_config_call', 0xE8, hook(cfg))
    branch('session-start tail jump', 'bootstrap.start_session_tail', 0xE9, hook('start_session_tail_hook'))
    # install_continuous_visuals
    step = hook('g_visual_client_step')
    for name, k in (('camera visual-step operand', 'visual.camera_step_operand'), ('laser visual-step operand', 'visual.laser_step_operand'),
                    ('scripted-model visual-step operand', 'visual.model_step_operand')):
        pointer(name, L[k], va(L['visual.retail_step']), step)
    # install_keyboard_timing
    add('keyboard private-frame increment', L['keyboard.input_frame_increment'], b'\xFF\x86\x28\x0E\x00\x00', bytes([NOP]) * 6)
    branch('keyboard hardware-poll call', 'keyboard.hardware_poll', 0xE8, hook('poll_keyboard_at_retail_rate'))
    branch('keyboard autorepeat call', 'keyboard.check_repeat', 0xE8, hook('check_keyboard_repeat_at_retail_rate'))
    # install_camera_timing (the scrollBy vtable slot is data: written at run time)
    for name, k, h in (('held zoom-in behavior', 'camera_input.zoom_in_behavior_function', 'held_zoom_in_at_retail_speed'),
                       ('held zoom-out behavior', 'camera_input.zoom_out_behavior_function', 'held_zoom_out_at_retail_speed')):
        add(name, L[k], b'\x80\x7C\x24\x08\x00', b'\xE9' + rel(L[k] + 5, hook(h)))
    pointer('camera shake damping operand', L['camera_input.shake_decay_operand'], va(L['camera_input.retail_shake_decay']), hook('g_camera_shake_decay'))
    # install_frame_authored_effects
    frame = hook('get_retail_visual_frame')
    for name, k, edi in (('tracer reset frame read', 'visual.tracer_reset_frame_call', False),
                         ('tracer update frame read', 'visual.tracer_update_frame_call', True),
                         ('cloud-effect frame read', 'visual.cloud_frame_call', False),
                         ('Anim2D timestamp frame read', 'visual.anim2d_timestamp_frame_call', False),
                         ('Anim2D update frame read', 'visual.anim2d_update_frame_call', False)):
        r = L[k]
        if edi: add(name, r, b'\x8B\x01\x57\xFF\x50\x78', b'\x57\xE8' + rel(r + 6, frame))
        else: add(name, r, b'\x8B\x01\xFF\x50\x78', b'\xE8' + rel(r + 5, frame))
    # install_particle_and_cursor_timing (the opcodes before both operands are only checked, not changed)
    branch('FX particle simulation call', 'visual.particle_simulation', 0xE8, hook('update_particles_at_retail_rate'))
    pointer('GPU particle client-FPS operand', L['visual.gpu_particle_fps_operand'], va(L['timing.client_fps']), hook('g_retail_visual_fps'))
    pointer('radius-cursor frames-per-millisecond operand', L['visual.radius_cursor_fps_operand'],
            va(L['visual.retail_frames_per_millisecond']), hook('g_client_frames_per_millisecond'))
    # install_phase_scheduler
    b = L['scheduler.phase_batch_block']
    add('logic-phase batching block', b,
        bytes([0x8D, 0x47, 0xFF, 0x0F, 0xAF, 0xC1, 0x99, 0x6A, 0x06, 0x5E, 0xF7, 0xFE, 0x40, 0x6B, 0xC0, 0x06, 0x99, 0xF7, 0xF9, 0x8B, 0xF0, 0x46]),
        pad(b'\x51\x57\xE8' + rel(b + 7, hook('get_phase_batch_limit')) + b'\x8B\xF0', 22))
    i = L['scheduler.phase_interpolation_function']
    add('logic-phase interpolation function', i, b'\xF3\x0F\x2A\x41\x40', b'\xE9' + rel(i + 5, hook('update_phase_interpolation')))
    f = L['scheduler.client_slice_flush.instruction'] - 34
    flush_target = va(L['scheduler.client_slice_flush.target'])
    old = (b'\xA1' + u32(va(L['timing.client_fps'])) + b'\x33\xD2\xF7\x35' + u32(va(L['timing.logic_fps'])) +
           b'\x6A\x06\x8B\xC8\x58\x99\xF7\xF9\x5F\x8B\xC8\x8B\x45\x08\x99\xF7\xF9\x85\xD2\x75\x05\xE8' + rel(f + 39, flush_target))
    new = pad(b'\xFF\x75\x08\xE8' + rel(f + 8, hook('is_client_slice_end')) + b'\x5F\x85\xC0\x74\x05\xE8' + rel(f + 18, flush_target), 39)
    add('client-slice Drawable flush block', f, old, new)
    # install_w3d_clock
    acc, step_ms, adv = va(L['timing.w3d_accumulated_time_ms']), va(L['timing.w3d_milliseconds_per_frame']), hook('advance_w3d_time')
    s = L['w3d_clock.special_advance_block']
    add('special W3D time advance', s, b'\xA1' + u32(acc) + b'\x03\x05' + u32(step_ms) + b'\x50\xA3' + u32(acc),
        pad(b'\x6A\x01\xE8' + rel(s + 7, adv) + b'\x50', 17))
    n = L['w3d_clock.normal_advance_block']
    add('normal W3D time advance', n, b'\xA1' + u32(step_ms) + b'\x0F\xAF\xC6\x01\x05' + u32(acc) + b'\xFF\x35' + u32(acc),
        pad(b'\x56\xE8' + rel(n + 6, adv) + b'\x50', 20))
    # install_frame_limiter
    add('display limiter branch', L['pacing.display_limiter_branch'], b'\x7D\x13', b'\xEB\x13')
    k = L['pacing.limiter_interval_block']
    old = (b'\xDB\x86\x64\x01\x00\x00\x8B\xD8\xD8\x0D' + u32(va(L['pacing.network_scale'])) + b'\xD8\x3D' +
           u32(va(L['pacing.milliseconds_per_logic_frame'])) + b'\xE8' + rel(k + 25, va(L['pacing.limiter_conversion_target'])))
    add('retail frame-limiter interval', k, old, pad(b'\x8B\xD8\x56\xE8' + rel(k + 8, hook('get_retail_limiter_interval')), 25))
    return out + daisy_edits(layout, pe, sym)


def daisy_edits(layout, pe, sym):
    """DAISY's own edits (not upstream), with or without the FPS patch: the camera's highest point, scaled for big
    screens (i686/camera.c). Empty when the site is not found."""
    base = pe_sections.image_base(pe)
    c = camera_max_height_site(pe, layout)
    t = coff_link.find(sym, 'sage_camera_max_height_hook')
    if c is None or t is None: return []
    new = b'\xE8' + struct.pack('<i', t - (base + c + 5)) + bytes([NOP, NOP])
    out = [Edit('camera max height', c, b'\xD9\x5E\x08\x80\x7D\xFF\x00', new)]
    r = terrain_ray_sites(pe)
    hn, hp = coff_link.find(sym, 'sage_triangle_normal_sse'), coff_link.find(sym, 'sage_triangle_plane_sse')
    if r and hn is not None and hp is not None:
        for i, (n, p) in enumerate(r['pairs'], 1):
            for name, site, hook in ((f'terrain ray normal {i}', n, hn), (f'terrain ray plane {i}', p, hp)):
                old = pe_sections.read(pe, site, 5)
                out.append(Edit(name, site, old, b'\xE8' + struct.pack('<i', hook - (base + site + 5))))
    for i, (rva, n, old) in enumerate(float_copy_sites(pe), 1):
        out.append(Edit(f'float copy {i}', rva, old, float_copy_code(n, len(old))))
    fa, hf = frame_average_site(pe), coff_link.find(sym, 'sage_frame_time_capped')
    if fa is not None and hf is not None:
        out.append(Edit('frame-time average cap', fa, FRAME_AVG_OLD, b'\xE8' + struct.pack('<i', hf - (base + fa + 5)) + bytes([NOP]) * 3))
    return out


# the 64-frame average of the match's frame rate (i686/frame_average.c): "mov ecx, [eax]; sub [esi+15Ch], ecx;
# mov ecx, [frame time]" (the ring slot leaving the sum, this frame's time), then the two instructions replaced
FRAME_AVG_SIG = bytes.fromhex('8b08298e5c0100008b0d')
FRAME_AVG_OLD = bytes.fromhex('89088b8660010000')       # mov [eax], ecx; mov eax, [esi+160h]


def frame_average_site(pe):
    """RVA of "mov [eax], ecx; mov eax, [esi+160h]" in the frame-rate average, or None. Must match exactly once."""
    hits = []; i = pe.find(FRAME_AVG_SIG)
    while i >= 0:
        if pe[i + 14:i + 22] == FRAME_AVG_OLD: hits.append(i + 14)
        i = pe.find(FRAME_AVG_SIG, i + 1)
    if len(hits) != 1: return None
    return _off_to_rva(pe, hits[0])


def float_copy_sites(pe):
    """Matrix and vector copies (operator=) the compiler wrote as x87 loads and stores, slow under Rosetta: "mov eax,
    ecx; mov ecx, [esp+4]", then fld/fstp of floats 0, 4, 8, ... in order, then "ret 4". [(RVA, float count, the
    function's bytes)]. Matrix3D's copy alone took 2.6% of the game's main thread on an M1 Max."""
    import re
    rx = re.compile(rb'\x8b\xc1\x8b\x4c\x24\x04((?:\xd9\x01\xd9\x18|\xd9\x41.\xd9\x58.)+)\xc2\x04\x00', re.S)
    out = []
    for m in rx.finditer(pe):
        body, i, n = m.group(1), 0, 0
        while i < len(body):
            if body[i:i + 4] == b'\xd9\x01\xd9\x18' and n == 0: i += 4
            elif body[i:i + 2] == b'\xd9\x41' and body[i + 3:i + 5] == b'\xd9\x58' and body[i + 2] == body[i + 5] == 4 * n: i += 6
            else: break
            n += 1
        if i != len(body) or n < 3: continue   # 2 floats: too short for the replacement (and too small to matter)
        rva = _off_to_rva(pe, m.start())
        if rva is not None: out.append((rva, n, m.group(0)))
    return out


def float_copy_code(n, size):
    """The same copy as moves (bit for bit, signalling NaNs included), padded with int3 to the original size: EAX = the
    destination (returned), ECX = the source (both overwritten by the original too); ESI and EDI saved."""
    code = (b'\x8b\xc1\x8b\x4c\x24\x04'                        # mov eax, ecx; mov ecx, [esp+4]
            b'\x56\x57\x8b\xf1\x8b\xf8' + b'\xb9' + struct.pack('<I', n) +   # push esi; push edi; mov esi, ecx; mov edi, eax; mov ecx, n
            b'\xf3\xa5\x5f\x5e\xc2\x04\x00')                    # rep movsd; pop edi; pop esi; ret 4
    assert len(code) <= size
    return code + b'\xcc' * (size - len(code))


TRI_NORMAL_SIG = bytes.fromhex('558bec83ec10568bf18b4610f30f1018')        # push ebp; ...; mov esi, ecx; mov eax, [esi+10h]; movss xmm3, [eax]
TRI_PLANE_SIG = bytes.fromhex('8b4424088b480cd94108ff74240cd84808d94104')  # x87 dot(normal, p0), then the ray-triangle test


def terrain_ray_sites(pe):
    """The height map's Cast_Ray calls the triangle-normal and plane helpers twice each (two triangles per cell):
    {'pairs': [(normal call RVA, plane call RVA), x2], 'ray_test': VA of the game's ray-triangle test}, or None.
    Each helper must match exactly once; the two Cast_Ray pairs are the "normal call, then plane call" pairs that sit
    within 0x80 bytes of each other (another caller elsewhere makes a single pair)."""
    def one(sig):
        i = pe.find(sig)
        if i < 0 or pe.find(sig, i + 1) >= 0: return None
        return _off_to_rva(pe, i)
    tn, tp = one(TRI_NORMAL_SIG), one(TRI_PLANE_SIG)
    if tn is None or tp is None: return None
    if pe_sections.read(pe, tp + 0x28, 1) != b'\xE8': return None
    ray_test = tp + 0x2d + struct.unpack('<i', pe_sections.read(pe, tp + 0x29, 4))[0]
    calls = []
    for sec in pe_sections.sections(pe):
        if not sec[0].startswith('.text'): continue
        seg = pe[sec[3]:sec[3] + sec[4]]; i = seg.find(b'\xE8')
        while 0 <= i <= len(seg) - 5:
            rva = sec[1] + i; t = rva + 5 + struct.unpack_from('<i', seg, i + 1)[0]
            if t == tn: calls.append(('N', rva))
            elif t == tp: calls.append(('P', rva))
            i = seg.find(b'\xE8', i + 1)
    calls.sort(key=lambda c: c[1])
    pairs = [(a[1], b[1]) for a, b in zip(calls, calls[1:]) if a[0] == 'N' and b[0] == 'P' and b[1] - a[1] < 0x20]
    close = [(x, y) for x, y in zip(pairs, pairs[1:]) if y[0] - x[0] < 0x80]
    if len(close) != 1: return None
    return {'pairs': list(close[0]), 'ray_test': pe_sections.image_base(pe) + ray_test}


def _off_to_rva(pe, off):
    for sec in pe_sections.sections(pe):
        if sec[3] <= off < sec[3] + sec[4]: return sec[1] + off - sec[3]
    return None


def camera_max_height_site(pe, layout):
    """RVA of the store of the map's cameraMaxHeight into the camera's limits, or None. The function asks the map for
    the value ("fstp [esi+8]; cmp byte [ebp-1], 0" = found?) and otherwise falls back to GlobalData's
    DefaultCameraMaxHeight ("jne; mov eax, [TheGlobalData]; fld [eax+off]; fstp [esi+8]"). Must match exactly once."""
    import sage_fps
    off = sage_fps.ini_field_offset(pe, 'DefaultCameraMaxHeight')
    if not off: return None
    gd = pe_sections.image_base(pe) + layout['timing.global_data_pointer']
    sig = (b'\xD9\x5E\x08\x80\x7D\xFF\x00\x75\x0E\xA1' + struct.pack('<I', gd) + b'\xD9\x80' + struct.pack('<I', off) +
           b'\xD9\x5E\x08')
    i = pe.find(sig)
    if i < 0 or pe.find(sig, i + 1) >= 0: return None
    for sec in pe_sections.sections(pe):
        if sec[3] <= i < sec[3] + sec[4]: return sec[1] + i - sec[3]
    return None


def apply_edits(pe, edits):
    """The exe with every edit written; each site must still hold its expected bytes."""
    out = bytearray(pe)
    for e in edits:
        o = pe_sections.rva_to_off(pe, e.rva)
        if bytes(out[o:o + len(e.old)]) != e.old: raise ValueError(f'{e.name}: unexpected bytes at RVA {e.rva:#x}')
        out[o:o + len(e.new)] = e.new
    return bytes(out)
