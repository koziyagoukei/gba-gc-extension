"""A sample E8 Lab for tools/audit-selftest.sh: plan 7890 of the E8 native check
(e8-native-talk.txt: two turns of Sleep Talk, as Expansion played them) written as
the lines of a Lab reference, with the battle id of Lab N.
  e8-lab-sample.py log N       > lines for tools/e8_lab_expected.py and battle-e8labsim
  e8-lab-sample.py expect N IN OUT     tools/e8_lab_expected.py with only that Lab designed
"""
import os
import re
import sys
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
n = int(sys.argv[2])
if sys.argv[1] == 'log':
    lines = open(os.path.join(HERE, 'e8-native-talk.txt')).read().splitlines()
    data = bytearray(b''.join(bytes.fromhex(re.search(r'hex=(\w+)', x).group(1)) for x in lines if 'E8N_HEX id=7890 ' in x))
    data[16:20] = (0x4C414200 + n).to_bytes(4, 'little')
    data[6] |= 0x80  # RULE_FIXED_SEED
    crc = zlib.crc32(data)
    print('E8LAB L%d v=26 bytes=%d crc=%d rules=%d mons=1 unsup=0' % (n, len(data), crc - (crc >> 31 << 32),
                                                                     int.from_bytes(data[6:8], 'little')))
    for off in range(0, len(data), 100):
        print('E8LABHEX L%d off=%d hex=%s' % (n, off, data[off:off + 100].hex()))
    for x in lines:
        f = dict(re.findall(r'(\w+)=(\S+)', x))
        head = 'lab=%d seed=0 n=%d' % (n, int(f['id']) - 7890)
        if 'E8N_MON' in x:
            print('E8LMON %s side=%s slot=%s start=0 hp=%s max=400 status=%s item=%s pp=%s' % (
                head, f['side'], f['slot'], f['hp'], f['status'], f['item'], f['pp']))
        elif 'E8N_POS' in x:
            pos = f
        elif 'E8N_LIM' in x:
            foe = f['b'] == '1'
            print('E8LPOS %s b=%s slot=0 sel=%s atk=0 def=%s seeded=0 wish=0 choice=%s taunt=0 last=%s types=1,1' % (
                head, f['b'], f['sel'], pos['def'], 0 if foe else 214, f['last']))
            if not foe:
                print('E8LCALL %s b=0 move=%s target=0' % (head, f['res']))
        elif 'E8N_CASE' in x:
            print('E8LREF %s turns=%s end=0 plan=0000ffff0000' % (head, f['turns']))
else:
    sys.path.insert(0, os.path.join(HERE, '..'))
    import e8_lab_expected as e
    e.LABS.clear()
    e.lab(n, 'sample', [[e.TALK, e.HARDEN, 14]], 2, seen=e.player(e.TALK), talk={'called': 2})
    e.MOVES[14] = 'Swords Dance'
    sys.argv = ['e8_lab_expected.py'] + sys.argv[3:]
    sys.exit(e.main())
