"""The code edits baked into the exe are exactly the ones the upstream installer writes at run time, then DAISY's own."""
import os, struct, sys, unittest
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, HERE)
import capstone
from tests.gamefiles import KW

# every code write in upstream/game_patches.c install_* and runtime.c install_bootstrap_hooks (data writes such as the
# scrollBy and audio vtable slots stay at run time)
UPSTREAM_CODE_WRITES = [
    'runtime-config call', 'session-start tail jump',                                              # runtime.c
    'camera visual-step operand', 'laser visual-step operand', 'scripted-model visual-step operand',  # continuous visuals
    'keyboard private-frame increment', 'keyboard hardware-poll call', 'keyboard autorepeat call',  # keyboard
    'held zoom-in behavior', 'held zoom-out behavior', 'camera shake damping operand',               # camera
    'tracer reset frame read', 'tracer update frame read', 'cloud-effect frame read',                # frame-authored
    'Anim2D timestamp frame read', 'Anim2D update frame read',
    'FX particle simulation call', 'GPU particle client-FPS operand',                                # particles, cursor
    'radius-cursor frames-per-millisecond operand',
    'logic-phase batching block', 'logic-phase interpolation function', 'client-slice Drawable flush block',
    'special W3D time advance', 'normal W3D time advance',
    'display limiter branch', 'retail frame-limiter interval',
]

DAISY_CODE_WRITES = ['camera max height',   # DAISY only, after upstream's (bake.py camera_max_height_site)
                     'terrain ray normal 1', 'terrain ray plane 1', 'terrain ray normal 2', 'terrain ray plane 2'] + [  # terrain_ray_sites
                     f'float copy {i}' for i in range(1, 10)]   # float_copy_sites


@unittest.skipUnless(os.path.exists(KW), 'KW exe not present')
class Bake(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        import sage_fps, pe_sections
        cls.pe = open(KW, 'rb').read()
        cls.layout = sage_fps.resolve(KW)
        cls.L, cls.crva, cls.drva = sage_fps.build_hooks(cls.pe, cls.layout, 60)
        import bake
        cls.edits = bake.plan_edits(cls.layout, cls.pe, cls.L.symbols)
        cls.base = pe_sections.image_base(cls.pe)

    def test_edit_count_matches_upstream(self):
        # upstream's code writes, in order, then the DAISY-only ones
        self.assertEqual([e.name for e in self.edits], UPSTREAM_CODE_WRITES + DAISY_CODE_WRITES)

    def test_camera_max_height_site(self):
        import bake, struct
        e = next(e for e in self.edits if e.name == 'camera max height')
        self.assertEqual(e.rva + self.base, 0x76a100)   # KW 1.02 EA/Origin 2009
        target = self.base + e.rva + 5 + struct.unpack_from('<i', e.new, 1)[0]
        self.assertEqual(e.new[0], 0xE8); self.assertEqual(e.new[5:], b'\x90\x90')
        self.assertLess(self.base + self.crva - 1, target)

    def test_terrain_ray_sites(self):
        import bake
        r = bake.terrain_ray_sites(self.pe)
        self.assertEqual([(self.base + n, self.base + p) for n, p in r['pairs']], [(0x7b45ca, 0x7b45df), (0x7b4604, 0x7b4616)])
        self.assertEqual(r['ray_test'], 0x89e61a)   # KW 1.02 EA/Origin 2009
        code = (self.base + self.crva, self.base + self.crva + len(self.L.code))
        for e in self.edits:
            if not e.name.startswith('terrain ray'): continue
            self.assertEqual(e.old[0], 0xE8, e.name)
            target = self.base + e.rva + 5 + struct.unpack_from('<i', e.new, 1)[0]
            self.assertTrue(code[0] <= target < code[1], e.name)

    def test_float_copies(self):
        import bake
        sites = bake.float_copy_sites(self.pe)
        self.assertEqual([(self.base + r, n) for r, n, _ in sites][:2], [(0x47286e, 12), (0x4766d5, 6)])
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        for e in self.edits:
            if not e.name.startswith('float copy'): continue
            ins = [(i.mnemonic, i.op_str) for i in md.disasm(e.new, 0)]
            self.assertEqual(ins[:2], [('mov', 'eax, ecx'), ('mov', 'ecx, dword ptr [esp + 4]')], e.name)
            self.assertIn(('rep movsd', 'dword ptr es:[edi], dword ptr [esi]'), ins, e.name)
            self.assertEqual(ins[ins.index(('ret', '4'))-2:ins.index(('ret', '4'))], [('pop', 'edi'), ('pop', 'esi')], e.name)

    def test_every_old_matches_image(self):
        import pe_sections
        for e in self.edits:
            self.assertEqual(pe_sections.read(self.pe, e.rva, len(e.old)), e.old, e.name)
            self.assertEqual(len(e.old), len(e.new), e.name)

    def test_redirects_point_into_hooks(self):
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        code = (self.base + self.crva, self.base + self.crva + len(self.L.code))
        data = (self.base + self.drva, self.base + self.drva + len(self.L.data) + self.L.bss_size)
        for e in self.edits:
            if e.name.endswith('operand'):
                v = struct.unpack('<I', e.new)[0]
                self.assertTrue(data[0] <= v < data[1], e.name)
                continue
            calls = [i for i in md.disasm(e.new, self.base + e.rva) if i.mnemonic in ('call', 'jmp')]
            if e.name in ('display limiter branch', 'keyboard private-frame increment') or e.name.startswith('float copy'): continue   # rewritten in place
            self.assertTrue(calls, e.name)
            self.assertTrue(code[0] <= int(calls[0].op_str, 16) < code[1], e.name)

    def test_every_hook_is_reachable_by_direct_call(self):
        import coff_link
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        cva = self.base + self.crva
        targets = set()
        for e in self.edits:
            targets |= {int(i.op_str, 16) for i in md.disasm(e.new, self.base + e.rva) if i.mnemonic in ('call', 'jmp') and i.op_str.startswith('0x')}
        anchor = coff_link.find(self.L.symbols, 'sage_discovery_anchor')
        for i in md.disasm(self.L.code[anchor - cva:], anchor):
            if i.mnemonic in ('call', 'jmp') and i.op_str.startswith('0x'): targets.add(int(i.op_str, 16))
            if i.mnemonic == 'ret': break
        all_calls = {int(i.op_str, 16) for i in md.disasm(self.L.code, cva) if i.mnemonic == 'call' and i.op_str.startswith('0x')}
        self.assertIn(anchor, all_calls, 'the discovery anchor is called directly')
        for h in ('scroll_by_at_retail_speed', 'update_audio_at_retail_rate', 'held_zoom_in_at_retail_speed',
                  'poll_keyboard_at_retail_rate', 'get_retail_limiter_interval', 'runtime_config_thiscall_hook'):
            self.assertIn(coff_link.find(self.L.symbols, h), targets, h)

    def test_every_original_target_is_reachable_by_direct_call(self):
        """targets the hooks call through pointers lost their direct call to the bake; DAISY must still find them"""
        import coff_link
        md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
        cva = self.base + self.crva
        calls = {int(i.op_str, 16) for i in md.disasm(self.L.code, cva) if i.mnemonic == 'call' and i.op_str.startswith('0x')}
        for k in ('bootstrap.runtime_config_call.target', 'bootstrap.start_session_tail.target', 'keyboard.hardware_poll.target',
                  'keyboard.check_repeat.target', 'visual.particle_simulation.target', 'audio.update_function',
                  'camera_input.scroll_by_function'):
            self.assertIn(self.base + self.layout[k], calls, k)

    def test_edits_do_not_overlap(self):
        spans = sorted((e.rva, e.rva + len(e.new), e.name) for e in self.edits)
        for a, b in zip(spans, spans[1:]):
            self.assertLessEqual(a[1], b[0], (a[2], b[2]))

if __name__ == '__main__': unittest.main()
