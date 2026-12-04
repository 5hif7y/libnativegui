"""Regression tests of rename.py on small synthetic trees.

    python tools/nui_rename/test_rename.py

Standard library only; each test builds its tree in a temporary directory.
"""
import contextlib
import io
import os
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True   # no __pycache__ in the source tree
import rename  # noqa: E402

# A gw.h whose window-icon function (-> nui_wsi.h) uses a type declared by a
# lone forward typedef that belongs to a later header (GW_Image -> nui_gfx.h).
GW_H = '''#ifndef GW_H
#define GW_H

#include <stdint.h>

typedef struct GW_Window GW_Window;

typedef struct GW_Image GW_Image;

void GW_SetWindowIcon(GW_Window *window, GW_Image *icon);

GW_Image *GW_LoadImage(const char *path);

#endif // GW_H
'''

# What feature/event-backend brings before the rename: one of the split's
# target headers already exists.
EVT_BACKEND_H = '''#ifndef NUI_EVT_BACKEND_H
#define NUI_EVT_BACKEND_H

typedef struct NuiEventBackend NuiEventBackend;

#endif // NUI_EVT_BACKEND_H
'''


class SplitForwardTypedef(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp(prefix='nui_rename_test_')
        self.addCleanup(shutil.rmtree, self.root)
        self.put('include/gw.h', GW_H)

    def put(self, rel, text):
        p = os.path.join(self.root, *rel.split('/'))
        os.makedirs(os.path.dirname(p), exist_ok=True)
        with open(p, 'w', encoding='utf-8', newline='') as f:
            f.write(text)

    def get(self, rel):
        with open(os.path.join(self.root, *rel.split('/')), encoding='utf-8') as f:
            return f.read()

    def run_tool(self):
        mapping = rename.Mapping(rename.load_mapping(os.path.join(HERE, 'mapping.tsv')))
        tree = rename.Tree(self.root, use_git=False)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            status = rename.apply(tree, mapping)
        self.assertEqual(status, 0, out.getvalue())
        return out.getvalue()

    def assert_declared_before_use(self):
        wsi = self.get('include/nui_wsi.h')
        decl = wsi.find('typedef struct NuiImage NuiImage;')
        use = wsi.find('NuiImage *icon')
        self.assertNotEqual(use, -1, wsi)
        self.assertNotEqual(decl, -1, 'nui_wsi.h uses NuiImage without declaring it:\n' + wsi)
        self.assertLess(decl, use, wsi)
        self.assertNotIn('typedef struct NuiImage NuiImage;', self.get('include/nui_gfx.h'))

    def test_all_targets_new(self):
        self.run_tool()
        self.assert_declared_before_use()

    def test_target_already_exists(self):
        # feature/event-backend merged before the rename: the typedef must still
        # move to nui_wsi.h, and the existing header must stay as it was.
        self.put('include/nui_evt_backend.h', EVT_BACKEND_H)
        self.run_tool()
        self.assert_declared_before_use()
        self.assertEqual(self.get('include/nui_evt_backend.h'), EVT_BACKEND_H)


if __name__ == '__main__':
    unittest.main()
