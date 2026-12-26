"""Check deployment without using any game files."""
from hashlib import sha256
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest import TestCase, main
from unittest.mock import patch

import install


class InstallerTest(TestCase):
    def test_install_update_and_restore(self):
        exe, stock = b"test executable", b"test stock SDL"
        proxy = install.PROXY.read_bytes()
        with TemporaryDirectory(prefix="remix test ") as folder:
            root = Path(folder)
            (root / "Open1560.exe").write_bytes(exe)
            active = root / "SDL3.dll"
            backup = root / "base.dll"
            active.write_bytes(stock)
            with patch.multiple(install, GAME_SHA=sha256(exe).hexdigest(),
                                SDL_SHA=sha256(stock).hexdigest()):
                install.install(root, install.PROXY, False)
                self.assertEqual(active.read_bytes(), proxy)
                self.assertEqual(backup.read_bytes(), stock)
                install.install(root, install.PROXY, False)
                self.assertEqual(backup.read_bytes(), stock)
                install.install(root, install.PROXY, True)
                self.assertEqual(active.read_bytes(), stock)
                backup.write_bytes(b"wrong backup")
                with self.assertRaises(ValueError):
                    install.install(root, install.PROXY, False)
                self.assertEqual(active.read_bytes(), stock)


if __name__ == "__main__":
    main()
