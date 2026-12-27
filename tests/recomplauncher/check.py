"""recomplauncher.json against its schema (docs/recomplauncher.schema.json of elripalda/RecompLauncher) and against the
game: every key it writes must be one settings.cpp reads, with the value the game has at first as its default.
    check.py <recomplauncher.schema.json>"""
import json
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
errors = []


def valid(value, schema, root, at):
    """The part of JSON Schema that file uses."""
    if '$ref' in schema:
        schema = root['definitions'][schema['$ref'].rsplit('/', 1)[1]]
    kinds = {'object': dict, 'array': list, 'string': str, 'boolean': bool, 'number': (int, float), 'integer': int}
    kind = schema.get('type')
    for one in [kind] if isinstance(kind, str) else []:
        if not isinstance(value, kinds[one]):
            errors.append(f'{at}: not a {one}')
            return
    if 'enum' in schema and value not in schema['enum']:
        errors.append(f'{at}: {value!r} is not one of {schema["enum"]}')
    if isinstance(value, str):
        if 'pattern' in schema and not re.search(schema['pattern'], value):
            errors.append(f'{at}: {value!r} does not match {schema["pattern"]}')
        if len(value) < schema.get('minLength', 0):
            errors.append(f'{at}: too short')
    if isinstance(value, list):
        if not schema.get('minItems', 0) <= len(value) <= schema.get('maxItems', 1 << 30):
            errors.append(f'{at}: {len(value)} items')
        for i, item in enumerate(value):
            valid(item, schema.get('items', {}), root, f'{at}[{i}]')
    if isinstance(value, dict):
        for key in schema.get('required', []):
            if key not in value:
                errors.append(f'{at}: no {key}')
        for key, item in value.items():
            if 'propertyNames' in schema:
                valid(key, schema['propertyNames'], root, f'{at}.{key} (name)')
            if key in schema.get('properties', {}):
                valid(item, schema['properties'][key], root, f'{at}.{key}')
            elif schema.get('additionalProperties') is False:
                errors.append(f'{at}: {key} is not known')
            elif isinstance(schema.get('additionalProperties'), dict):
                valid(item, schema['additionalProperties'], root, f'{at}.{key}')


manifest = json.loads((ROOT / 'recomplauncher.json').read_text(encoding='utf-8'))
if len(sys.argv) > 1:
    schema = json.loads(pathlib.Path(sys.argv[1]).read_text(encoding='utf-8'))
    valid(manifest, schema, schema, 'recomplauncher.json')

read = set(re.findall(r'key == "(\w+)"', (ROOT / 'game/src/runtime/settings.cpp').read_text(encoding='utf-8')))
written = {k for c in manifest['config'] for part in ('always', 'new', 'ensure') for k in c.get(part, {})}
for s in manifest['settings']:
    keys = {k for c in s.get('choices', []) for k in c['set']} | ({s['slider']['key']} if 'slider' in s else set())
    written |= keys
    if set(s['defaults']) != keys:
        errors.append(f'{s["id"]}: its defaults are not for the keys it sets')
    if 'choices' in s and s['defaults'] not in [c['set'] for c in s['choices']]:
        errors.append(f'{s["id"]}: its default is not a choice')
errors += [f'settings.cpp does not read {k}' for k in sorted(written - read)]
# the game's first values: "bool vsync = false;", "Aspect aspect = Aspect::R4_3;" (the enum's numbers from its own line)
header = (ROOT / 'game/src/runtime/settings.h').read_text(encoding='utf-8')
for s in manifest['settings']:
    for key, value in s['defaults'].items():
        first = re.search(r'\b(\w+) (?:\w+ = [^;]*, )?%s = ([\w:]+)' % key, header)
        if not first:
            errors.append(f'settings.h has no first value for {key}')
            continue
        text = first[2]
        if '::' in text:
            names = re.search(r'enum class %s[^{]*\{([^}]*)\}' % text.split('::')[0], header)[1]
            text = str([n.split('=')[0].strip() for n in names.split(',')].index(text.split('::')[1]))
        text = {'true': '1', 'false': '0'}.get(text, text)
        if text != value:
            errors.append(f'{key}: the game starts with {text}, not {value}')
known = {'{data}', '{install}'} | {'{input:%s}' % i['id'] for i in manifest['inputs']}
for name in set(re.findall(r'\{[a-z][\w:]*\}', json.dumps(manifest))) - known:
    errors.append(f'{name} is not filled in')
print('\n'.join(errors) or f'recomplauncher.json: {len(written)} settings, no errors')
sys.exit(bool(errors))
