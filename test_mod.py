from unittest import TestCase, main
from tune import *

class ModTests(TestCase):
    root=Path.home()/'Games/MidtownMadness'

    def test_archives(self):
        for archive in ['core.ar','audio.ar']:
            before=(self.root/'game'/archive).read_bytes()
            after=(self.root/'remix'/archive).read_bytes()
            touched=Counter()
            for (p,a,n),(q,b,m) in zip(entries(before),entries(after),strict=True):
                self.assertEqual(p,q)
                x,y=before[a:a+n],after[b:b+m]
                if x==y:continue
                if p.endswith('.DDS'):
                    h,w=unpack_from('<II',x,12)
                    self.assertEqual(unpack_from('<II',y,12),(2*h,2*w))
                    levels=unpack_from('<I',y,28)[0]
                    self.assertEqual(m,128+sum(2*max(1,(2*h)>>i)*max(1,(2*w)>>i) for i in range(levels)))
                    touched['textures']+=1
                elif p.endswith('.WAV'):
                    self.assertEqual(x[:44],y[:44])
                    self.assertEqual(n,m)
                    touched['audio']+=1
                elif p.endswith('.MMCARSIM'):
                    self.assertEqual(y,suspension(x))
                    self.assertNotIn('_OPP',p)
                    touched['cars']+=1
                else:
                    self.assertEqual(y,line(x))
                    self.assertEqual(len(x.splitlines()),len(y.splitlines()))
                    self.assertEqual(x.splitlines()[-1],y.splitlines()[-1])
                    touched['rivals']+=1
            self.assertEqual(touched,{'audio':60} if archive=='audio.ar' else {'cars':12,'rivals':155,'textures':1520})

    def test_controller(self):
        import tempfile
        with tempfile.TemporaryDirectory() as tmp:
            p=Path(tmp)/'profile.cfg'
            original=(self.root/'remix/players/player0.before-controls').read_bytes()
            p.write_bytes(original)
            controller(p)
            b=p.read_bytes()
            self.assertEqual(len(b),len(original))
            self.assertEqual(b[109:113],original[109:113])
            self.assertEqual(unpack_from('<iii',b,157+792+4*12),(2,4,10))
            self.assertEqual(unpack_from('<iii',b,157+792+20*12),(3,4,26))
            self.assertEqual(unpack_from('<iii',b,157+792+21*12),(3,4,25))

if __name__=='__main__':main()
