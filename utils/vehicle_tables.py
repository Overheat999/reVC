import math
import re
from contextlib import ExitStack
from pathlib import Path


STOCK_IDS = set(range(130, 237)) | {248, 249} | set(range(4800, 4809))
V53_AIR = {
    190: ('skimmer', 'SEAPLANE', 'water'),
    248: ('fighter', 'FIGHTER', 'fixed'),
    249: ('f18', 'FIGHTER', 'fixed'),
    4800: ('dodo', 'DODO', 'fixed'),
    4801: ('su27', 'FIGHTER', 'fixed'),
    4802: ('mig29', 'FIGHTER', 'fixed'),
    4803: ('shamal', 'SHAMAL', 'fixed'),
    4804: ('su25', 'FIGHTER', 'fixed'),
    4805: ('f5f', 'FIGHTER', 'fixed'),
    4806: ('f15e', 'FIGHTER', 'fixed'),
    155: ('hunter', 'HUNTER', 'rotor'),
    177: ('seaspar', 'SEASPAR', 'rotor'),
    195: ('rcraider', 'RCCOPTER', 'rotor'),
    199: ('sparrow', 'SPARROW', 'rotor'),
    217: ('maverick', 'MAVERICK', 'rotor'),
    218: ('vcnmav', 'COASTMAV', 'rotor'),
    227: ('polmav', 'POLMAV', 'rotor'),
    231: ('rcgoblin', 'RCGOBLIN', 'rotor'),
    4807: ('uh60', 'MAVERICK', 'rotor'),
    4808: ('ah6', 'SPARROW', 'rotor'),
}
BUILTIN = """
LANDSTAL IDAHO STINGER LINERUN PEREN SENTINEL PATRIOT FIRETRUK TRASH STRETCH MANANA INFERNUS
PONY MULE CHEETAH AMBULAN FBICAR MOONBEAM ESPERANT TAXI KURUMA BOBCAT MRWHOOP BFINJECT POLICE
ENFORCER SECURICA BANSHEE BUS RHINO BARRACKS TRAIN HELI DODO COACH CABBIE STALLION RUMPO RCBANDIT
MAFIA AIRTRAIN DEADDODO FLATBED YANKEE GOLFCART VOODOO WASHING CUBAN ROMERO PACKER ADMIRAL
GANGBUR ZEBRA TOPFUN GLENDALE OCEANIC HERMES SABRE1 SABRETUR PHEONIX WALTON REGINA COMET DELUXO
BURRITO SPAND BAGGAGE KAUFMAN RANCHER FBIRANCH VIRGO GREENWOO HOTRING SANDKING BLISTAC BOXVILLE
BENSON DESPERAD LOVEFIST BLOODRA BLOODRB BIKE MOPED DIRTBIKE ANGEL FREEWAY PREDATOR SPEEDER
REEFER RIO SQUALO TROPIC COASTGRD DINGHY MARQUIS CUPBOAT SEAPLANE SPARROW SEASPAR MAVERICK
COASTMAV POLMAV HUNTER RCBARON RCGOBLIN RCCOPTER FIGHTER SHAMAL
""".split()
STOCK_SPECIAL = {
    '!': set(BUILTIN[BUILTIN.index('BIKE'):BUILTIN.index('PREDATOR')]),
    '%': set(BUILTIN[BUILTIN.index('PREDATOR'):BUILTIN.index('SEAPLANE') + 1]),
    '$': set(BUILTIN[BUILTIN.index('SEAPLANE'):]),
}
ROLES = {
    (0, ''): 'road', (0x10000, '!'): 'bike', (0x80000, '%'): 'boat',
    (0x40000, '$'): 'fixed', (0x20000, '$'): 'rotor', (0x40000, '$%'): 'water',
}
CARRIERS = {
    'road': ('car', {'normal', 'poorfamily', 'richfamily', 'executive', 'worker', 'big', 'taxi'}),
    'bike': ('bike', {'moped', 'motorbike'}),
    'boat': ('boat', {'leisureboat', 'workerboat'}),
    'fixed': ('car', set()), 'rotor': ('car', set()), 'water': ('boat', set()),
}
NATIVE = {165: ('heli', 'HELI'), 180: ('plane', 'AIRTRAIN'), 181: ('plane', 'DEADDODO')}


def _lines(path, payload=None):
    if payload is None:
        try:
            payload = Path(path).read_bytes()
        except FileNotFoundError as exc:
            raise FileNotFoundError(f'Missing {path}; restore or migrate to INI') from exc
    rows = payload.split(b'\n')
    for number, raw in enumerate(rows, 1):
        if number < len(rows) and raw.endswith(b'\r'):
            raw = raw[:-1]
        where = f'{path}:{number}'
        if len(raw) > 511 or b'\0' in raw or b'\r' in raw:
            raise ValueError(f'Invalid bytes or line length: {where}')
        if number == 1 and raw.startswith(b'\xef\xbb\xbf'):
            raw = raw[3:]
        line = raw.decode('latin-1').strip(' \t')
        if line and not line.startswith('#'):
            yield where, line


def _number(text, where):
    if not re.fullmatch(r'[+-]?(?:[0-9]+(?:\.[0-9]*)?|\.[0-9]+)(?:[eE][+-]?[0-9]+)?', text):
        raise ValueError(f'Invalid number {text!r}: {where}')
    value = float(text)
    if (not math.isfinite(value) or abs(value) > 1e7 or
            (abs(value) <= 2.0 ** -150 and re.search('[1-9]', text.lower().split('e')[0]))):
        raise ValueError(f'Out of range {text!r}: {where}')
    return value


def _check_base(w, stock, where):
    for i, lo, hi in ((8, 1, 127), (12, 1, 5), (19, 0, 1), (25, 0, 2147483647), (31, 0, 3), (32, 0, 3)):
        if not re.fullmatch(r'[+-]?[0-9]+', w[i]) or not lo <= int(w[i]) <= hi:
            raise ValueError(f'Invalid integer in column {i + 1}: {where}')
    if (w[15] not in ('F', 'R', '4') or
            (w[16] not in ('P', 'D', 'E') and not (stock and w[16] == 'p')) or
            not re.fullmatch(r'(?:0[xX])?[0-9a-fA-F]+', w[30]) or int(w[30], 16) > 0xffffffff):
        raise ValueError(f'Invalid drive, engine or flags: {where}')
    n = {i: _number(w[i], where) for i in range(1, 30) if i not in (8, 12, 15, 16, 19, 25)}
    if (n[1] < 0.01 or min(n[2], n[3], n[4]) < 0.001 or not 0 <= n[13] <= 10000 or n[14] < 0 or
            (not stock and (n[13] <= 0 or n[14] <= 0 or n[24] < 0))):
        raise ValueError(f'Invalid mass, dimensions, drive or damage field: {where}')
    if not stock and not (int(w[30], 16) & 0xf0000) and (
            n[9] <= 0 or n[10] < 0 or not 0 <= n[11] <= 1 or n[17] < 0 or
            not 0 <= n[18] <= 1 or n[20] <= 0 or not 0 <= n[28] <= 1):
        raise ValueError(f'Invalid road parameters: {where}')


def _read_table(path, rows, allowed, stock=False, payload=None):
    ended = found = False
    for where, line in _lines(path, payload):
        if line.lower() == ';the end':
            ended = True
        if line.startswith(';'):
            continue
        if ended:
            raise ValueError(f'Data after end marker: {where}')
        w = re.split(r'[ \t]+', re.split(r'[ \t]+[;#]', line, maxsplit=1)[0])
        prefix = w[0] if w[0] in ('!', '$', '%') else ''
        if prefix not in allowed or len(w) != {'': 33, '!': 17, '$': 20, '%': 16}[prefix]:
            raise ValueError(f'Wrong file, prefix or number of columns: {where}')
        key = w[1 if prefix else 0].upper()
        if not re.fullmatch('[A-Z0-9_-]{1,15}', key) or (key in BUILTIN) != stock:
            raise ValueError(f'Invalid or reserved key {key}: {where}')
        if prefix:
            if key not in rows or prefix in rows[key]:
                raise ValueError(f'Orphan or duplicate {prefix} {key}: {where}')
            for text in w[2:]:
                _number(text, where)
            rows[key][prefix] = w
        else:
            if key in rows:
                raise ValueError(f'Duplicate {key}: {where}')
            _check_base(w, stock, where)
            rows[key] = {'': w}
        found = True
    if not found:
        raise ValueError(f'Empty {path}; restore or migrate to INI')


def _profiles(path, expected, rotor):
    seen = set()
    current = None
    first = False
    for where, raw in _lines(path):
        line = re.split('[#;]', raw, maxsplit=1)[0].strip()
        if not line:
            continue
        if line.startswith('['):
            match = re.fullmatch(r'\[\s*([A-Za-z0-9_-]{1,19})\s*\]', line)
            if first or not match:
                raise ValueError(f'Empty or malformed profile: {where}')
            current = match[1].lower()
            if current not in expected or current in seen:
                raise ValueError(f'Unknown, wrong-class or duplicate profile {current}: {where}')
            seen.add(current)
            first = True
            continue
        key, _, value = (part.strip().lower() for part in line.partition('='))
        if not current or not key or not value:
            raise ValueError(f'Invalid profile field: {where}')
        if ((key == 'inherit' and (not first or value == current or value not in seen)) or
                (key == 'model' and value != current) or
                (key == 'modelid' and (rotor or not re.fullmatch(r'[+]?[0-9]+', value) or
                                       int(value) != expected[current]))):
            raise ValueError(f'Invalid inheritance or model binding: {where}')
        first = False
    if first or not seen or seen != set(expected):
        raise ValueError(f'Empty or missing profile in {path}; restore INI, missing={sorted(set(expected) - seen)}')


def _snapshot(stock):
    vehicles = ['# v53: editable per-model physics. Keep these keys stable.']
    boats = ['# v53: water properties, one % row per boat or water plane.']
    for mid, (name, source, role) in V53_AIR.items():
        alias = f'V53_{mid}'
        base = stock[source][''].copy()
        base[0] = alias
        if base[16] == 'p':
            base[16] = 'P'
        flight = stock['SEAPLANE' if mid == 4800 else source]['$']
        vehicles.extend((f'# {mid} {name} ({source})', ' '.join(base), ' '.join(['$', alias, *flight[2:]])))
        if role == 'water':
            boats.append(' '.join(['%', alias, *stock[source]['%'][2:]]))
    return {name: ('\n'.join(lines) + '\n').encode('ascii') for name, lines in (
        ('vehicle_handling.ini', vehicles), ('boats.ini', boats))}


def validate_vehicles(cars, data_path, prepare=False):
    ids = {mid for mid, _, _, _ in cars}
    if len(ids) != len(cars) or not STOCK_IDS <= ids or (prepare and ids != STOCK_IDS):
        raise ValueError(f'Check duplicate IDs, missing v53 IDs {sorted(STOCK_IDS - ids)} or non-baseline migration')
    stock, dynamic = {}, {}
    _read_table(data_path('handling.ini'), stock, {'', '!', '$', '%'}, stock=True)
    missing = set(BUILTIN) - set(stock)
    if missing and (prepare or not missing <= {'KURUMA', 'TRAIN'}):
        raise ValueError(f'Missing handling.ini entries: {sorted(missing)}')
    for prefix, required in STOCK_SPECIAL.items():
        if required != {key for key, rows in stock.items() if prefix in rows}:
            raise ValueError(f'Invalid {prefix} set in handling.ini')
    generated = _snapshot(stock) if prepare else {}
    for file, allowed in (('vehicle_handling.ini', {'', '!', '$'}), ('boats.ini', {'%'})):
        _read_table(data_path(file), dynamic, allowed, payload=generated.get(file))
    if len(BUILTIN) + len(dynamic) > 384:
        raise ValueError('Handling capacity exceeded')
    used, fixed, rotors = set(), {}, {}
    for mid, name, parts, where in cars:
        key, carrier, rating = parts[4].upper(), parts[3], parts[7]
        if mid in NATIVE:
            if (carrier, key) != NATIVE[mid] or rating != 'ignore':
                raise ValueError(f'Changed native controller: {where}')
            continue
        if mid in V53_AIR:
            if (name, key) != V53_AIR[mid][:2]:
                raise ValueError(f'Changed v53 model or source: {where}')
            key = f'V53_{mid}'
        elif key.startswith('V53_'):
            raise ValueError(f'Reserved migration key: {where}')
        custom = mid not in STOCK_IDS or mid in V53_AIR
        table = dynamic if custom else stock
        if key not in table or (custom and key in used) or key in ('AIRTRAIN', 'DEADDODO', 'TRAIN'):
            raise ValueError(f'Missing, shared or incompatible handling key {key}: {where}')
        rows = table[key]
        w = rows['']
        role = ROLES.get((int(w[30], 16) & 0xf0000, ''.join(sorted(rows))))
        if not role or (mid in V53_AIR and role != V53_AIR[mid][2]):
            raise ValueError(f'Wrong special rows or migrated role for {key}: {where}')
        required_type, classes = CARRIERS[role]
        if carrier != required_type or (rating != 'ignore' and rating not in classes):
            raise ValueError(f'Invalid carrier or traffic class for {role}: {where}')
        if not custom:
            continue
        used.add(key)
        if role not in ('water', 'boat') and (
                float(w[21]) <= 0 or float(w[22]) < 0 or float(w[26]) <= float(w[27])):
            raise ValueError(f'Invalid wheel suspension for {key}: {where}')
        if role in ('fixed', 'water', 'rotor'):
            (rotors if role == 'rotor' else fixed)[name] = mid
    if set(dynamic) != used:
        raise ValueError(f'Unbound physics: {sorted(set(dynamic) - used)}')
    _profiles(data_path('aircraft.ini'), fixed, False)
    _profiles(data_path('heli.ini'), rotors, True)
    return generated


def prepare_v53(cars, folder, dry_run):
    folder = Path(folder)
    outputs = validate_vehicles(cars, folder.joinpath, prepare=True)
    files = {folder / name: payload for name, payload in outputs.items()}
    if any(path.exists() for path in files):
        if all(path.is_file() and path.read_bytes() == payload for path, payload in files.items()):
            return 'Unchanged: both v53 physics INIs already match'
        raise FileExistsError('Refusing to overwrite partial or edited vehicle_handling.ini / boats.ini')
    if dry_run:
        return 'Preview: 20 base rows, 20 flight rows, 1 water row; no files written'
    with ExitStack() as undo:
        for path, payload in files.items():
            with path.open('xb') as out:
                undo.callback(path.unlink)
                out.write(payload)
        undo.pop_all()
    return 'Created vehicle_handling.ini and boats.ini: 20 base, 20 flight, 1 water'
