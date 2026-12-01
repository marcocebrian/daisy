"""sage_fps.py bake, and DAISY's build applying it only to supported SAGE games."""
import hashlib, importlib.util, os, shutil, subprocess, sys, tempfile, unittest
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO = os.path.dirname(os.path.dirname(HERE))
KW = os.environ.get('SAGE_KW_DAT', os.path.expanduser('~/Library/Application Support/DAISY/Games/KW/data/RetailExe/1.2/cnc3ep1.dat'))
OTHER = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(KW))), 'msvcr80.dll')   # a PE that is no SAGE game
sha = lambda p: hashlib.sha256(open(p, 'rb').read()).hexdigest()
run = lambda *a: subprocess.run([sys.executable, '-I', '-B', os.path.join(HERE, 'sage_fps.py')] + list(a), capture_output=True, text=True)

@unittest.skipUnless(os.path.exists(KW), 'KW exe not present')
class Cli(unittest.TestCase):
    def setUp(self): self.d = tempfile.mkdtemp()
    def tearDown(self): shutil.rmtree(self.d)

    def test_bake_twice_is_identical(self):
        out = os.path.join(self.d, 'cnc3ep1.dat'); before = sha(KW)
        r = run('bake', KW, out); self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn('60 fps', r.stdout)
        first, mtime = sha(out), os.path.getmtime(out)
        r = run('bake', KW, out); self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertEqual(sha(out), first)
        self.assertEqual(os.path.getmtime(out), mtime, 'an unchanged result keeps its time (the converter caches by it)')
        self.assertEqual(sha(KW), before, 'the game file is never changed')

    @unittest.skipUnless(os.path.exists(OTHER), 'no second PE')
    def test_unsupported_exe_is_refused_untouched(self):
        out = os.path.join(self.d, 'x.dll'); before = sha(OTHER)
        r = run('bake', OTHER, out)
        self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
        self.assertFalse(os.path.exists(out))
        self.assertEqual(sha(OTHER), before)

    def test_bad_fps_is_refused(self):
        r = run('bake', KW, os.path.join(self.d, 'o.dat'), '--fps', '50')
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)

    def test_build_bakes_only_sage_games(self):
        spec = importlib.util.spec_from_file_location('daisy_build', os.path.join(REPO, 'tools', 'build.py'))
        b = importlib.util.module_from_spec(spec); spec.loader.exec_module(b)
        p = b.sage_fps_exe(KW, self.d)
        self.assertEqual(p, os.path.join(self.d, 'sage_fps', 'cnc3ep1.dat'))
        self.assertNotEqual(sha(p), sha(KW))
        if os.path.exists(OTHER): self.assertEqual(b.sage_fps_exe(OTHER, self.d), OTHER)
        os.environ['DAISY_SAGE_FPS'] = 'off'
        try: self.assertEqual(b.sage_fps_exe(KW, self.d), KW)
        finally: del os.environ['DAISY_SAGE_FPS']

if __name__ == '__main__': unittest.main()
