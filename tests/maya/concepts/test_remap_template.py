"""scripts/AErigRemapTemplate.mel writes the rigRemap attribute names out, because MEL cannot read RemapAttr. This reads both
as text, so a rename in cpp/core/Constants.h that leaves the template behind fails here and not in the Attribute Editor."""
import os
import re
import unittest

from rigtest.config import REPO_DIR

TEMPLATE = os.path.join(REPO_DIR, "scripts", "AErigRemapTemplate.mel")
CONSTANTS = os.path.join(REPO_DIR, "cpp", "core", "Constants.h")
# Attributes the template leaves to the editor's extra controls, so it never names them.
NOT_IN_TEMPLATE = {"Outputs", "RigRoot"}


def read(path):
    with open(path, encoding="utf-8") as handle:
        return handle.read()


def remap_constants():
    """RemapAttr's constants as {constant: attribute name}, for the ones with a string literal."""
    block = re.search(r"namespace RemapAttr\s*\{(.*?)\n\}", read(CONSTANTS), re.S).group(1)
    return dict(re.findall(r'const char\* (\w+)\{ "(\w+)" \}', block))


def template_names():
    """Every attribute name the template writes: the quoted names after a dot in a plug string (".channels", ".curve"), the
    $fields list, and the attribute the editor's custom control is given."""
    text = "\n".join(line.split("//")[0] for line in read(TEMPLATE).splitlines())
    names = set(re.findall(r'"\.(\w+)(?:\[|")', text))
    fields = re.search(r"string \$fields\[\] = \{(.*?)\};", text).group(1)
    names.update(re.findall(r'"(\w+)"', fields))
    names.add(re.search(r'-callCustom "\w+" "\w+" "(\w+)"', text).group(1))
    return names


class RemapTemplateMatchesRemapAttr(unittest.TestCase):

    def test_the_template_names_exactly_the_attributes_it_draws(self):
        expected = {name for constant, name in remap_constants().items() if constant not in NOT_IN_TEMPLATE}
        self.assertEqual(template_names(), expected)

    def test_the_constants_were_found(self):
        self.assertGreaterEqual(len(remap_constants()), 10)

    def test_the_module_file_puts_the_template_folder_on_the_script_path(self):
        self.assertIn("MAYA_SCRIPT_PATH +:= scripts", read(os.path.join(REPO_DIR, "RigModules.mod")).splitlines())
        self.assertTrue(os.path.isfile(TEMPLATE))


if __name__ == "__main__":
    unittest.main()
