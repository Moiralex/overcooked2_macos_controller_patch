"""Resolve Overcooked's managed input hooks by type, signature and IL."""
from struct import pack
import legacy
from cli_image import Image, blob, compact, require

BASE = legacy.BASE


def token(table, rid):
    require(0 < rid < 1 << 24, 'Invalid metadata token')
    return pack('<I', table << 24 | rid)


def unique(matches, name):
    hits = list(matches)
    require(len(hits) == 1, f'Expected one {name}, found {len(hits)}')
    return hits[0]


class Game(Image):
    def __init__(self, data):
        super().__init__(data)
        require(self.count(32) == 1 and self.string(self.row(32,1)[7]) == 'Assembly-CSharp',
                'Unexpected assembly')
        self.types = {}
        for table in (1, 2):
            for rid in range(1, self.count(table)+1):
                _, name, ns, *_ = self.row(table, rid)
                full = (self.string(ns)+'.' if ns else '') + self.string(name)
                self.types.setdefault((table,full), []).append(rid)
        require((2,'OC2Native') not in self.types and
                all(s[0] != b'.ocinput' for s in self.sections), 'Already patched')
        self.type_id('ClientPlayerControlsImpl_Default')

    def type_id(self, name, table=2):
        return unique(self.types.get((table,name), []), name)

    def member(self, owner, name, signature, table=6):
        if table == 10:
            parent = self.type_id(owner,1) << 3 | 1
            ids = (i for i in range(1,self.count(10)+1) if self.row(10,i)[0] == parent)
            col = 1
        else:
            t = self.type_id(owner)
            start = 4 if table == 4 else 5
            end = self.row(2,t+1)[start] if t < self.count(2) else self.count(table)+1
            ids = range(self.row(2,t)[start],end)
            col = 1 if table == 4 else 3
        sig = bytes.fromhex(signature) if isinstance(signature,str) else signature
        return unique((i for i in ids if self.string(self.row(table,i)[col]) == name
                       and blob(self.streams['#Blob'],self.row(table,i)[col+1]) == sig),
                      owner+'.'+name)

    def labels(self):
        rid = self.member('InControl.Xbox360MacProfile','.ctor','200001')
        code = self.body(rid)[0]
        labels = ['Microsoft Wireless 360 Controller','Mad Catz, Inc. Mad Catz FPS Pro GamePad',
                  'Mad Catz, Inc. MadCatz Call of Duty GamePad','©Microsoft Corporation Controller']
        tokens = []
        for slot, label in enumerate(labels,1):
            old = label.encode('utf-16le')
            heap = self.streams['#US']
            pattern = compact(len(old)+1)+old
            offset = heap.find(pattern)
            require(offset > 0 and heap.count(pattern)==1, 'Unexpected Xbox profile strings')
            needle = b'\x25'+bytes([0x16+slot])+b'\x72'+token(0x70,offset)+b'\xa2'
            require(code.count(needle)==1, 'Unknown Xbox profile layout')
            new = f'Microsoft GamePad-{slot}'.encode('utf-16le')+b'\0'
            tokens.append(token(0x70,self.add('#US',compact(len(new))+new)))
            code = code.replace(needle,needle[:3]+tokens[-1]+needle[-1:])
        self.rewrite(rid,code)
        return tokens[0]

    def bridge(self, library, direct, diagnostics):
        def string(s):
            return self.add('#Strings',s.encode()+b'\0')
        self.append(2,0x100181,string('OC2Native'),0,self.type_id('System.Object',1)<<2|1,
                    self.count(4)+1,self.count(6)+1)
        module = self.append(26,string(str(library)))
        calls = [('oc_direct' if direct else 'oc_bind','000208080e'),
                 ('oc_read','00030c080808'),('oc_tick','00010108')]
        if diagnostics:
            calls.append(('oc_move','000401080c0c08'))
        refs = []
        for name, signature in calls:
            name = string(name)
            sig = bytes.fromhex(signature)
            rid = self.append(6,0,0x80,0x2096,name,self.add('#Blob',compact(len(sig))+sig),
                              self.count(8)+1)
            self.append(28,0x203,rid<<1|1,name,module)
            refs.append(b'\x28'+token(6,rid))
        return refs

    def install(self, library, direct, diagnostics):
        bind, read, tick, *move = self.bridge(library,direct,diagnostics)
        first = self.labels()
        device = 'InControl.UnityInputDevice'
        getter = token(6,self.member(device,'get_JoystickId','200008'))
        for button in (False,True):
            kind = 'Button' if button else 'Analog'
            owner = 'InControl.Unity'+kind+'Source'
            sig = bytes([32,1,2 if button else 12,18])+compact(self.type_id('InControl.InputDevice')<<2)
            rid = self.member(owner,'GetState' if button else 'GetValue',sig)
            old = self.body(rid)[0]
            head = (b'\x03\x75'+token(2,self.type_id(device))+b'\x6f'+getter+
                    b'\x0a\x06\x02\x7b'+token(4,self.member(owner,kind+'Id','0608',4)))
            key = self.member(owner,'Get'+kind+'Key','00020e0808')
            unity = self.member('UnityEngine.Input','GetKey' if button else 'GetAxisRaw',
                                '0001020e' if button else '00010c0e',10)
            require(old == head+b'\x28'+token(6,key)+b'\x0b\x07\x28'+token(10,unity)+b'\x2a',
                    'Unexpected '+kind+' reader')
            # -2 falls through to Unity, all other values return immediately.
            result = bytes.fromhex('2200000000fe022a') if button else b'\x2a'
            prefix = head+bytes([22+button])+read+bytes.fromhex('2522000000c02e')
            self.rewrite(rid,prefix+bytes([len(result)])+result+b'\x26'+old,3)

        manager = device+'Manager'
        rid = self.member(manager,'DetectJoystickDevice','200201080e')
        old = self.body(rid)[0]
        check = self.member(manager,'HasAttachedDeviceWithJoystickId','20010208')
        require(b'\x28'+token(6,check) in old,'Unknown device detection logic')
        prefix = b'\x03\x04'+bind+b'\x2d\x01\x2a'
        if direct:
            prefix += b'\x72'+first+b'\x10\x02'
        self.rewrite(rid,prefix+old,3)
        rid = self.member(device,'Update','2002010b0c')
        old = self.body(rid)[0]
        require(old.startswith(b'\x02\x28'+token(6,self.member(device,'get_Profile',
                b'\x20\x00\x12'+compact(self.type_id('InControl.InputDeviceProfile')<<2)))), 'Unknown update logic')
        self.rewrite(rid,b'\x02\x28'+getter+tick+old,3)
        if diagnostics:
            owner = 'ClientPlayerControlsImpl_Default'
            vector = 'UnityEngine.Vector3'
            sig = bytes.fromhex('2002010c11')+compact(self.type_id(vector,1)<<2|1)
            rid = self.member(owner,'Update_MovementSuppression',sig)
            prefix = b'\x02\x28'+token(10,self.member('System.Object','GetHashCode','200008',10))
            for axis in ('x','z'):
                prefix += b'\x0f\x02\x7b'+token(10,self.member(vector,axis,'060c',10))
            prefix += b'\x02\x7b'+token(4,self.member(owner,'m_movementInputSuppressed','0602',4))
            self.rewrite(rid,prefix+move[0]+self.body(rid)[0],4)
        return self.emit()


def patch(original, library, refresh=True, direct=False, diagnostics=False):
    if not refresh:
        return legacy.patch(original,library,False,direct)
    return Game(original).install(library,direct,diagnostics)
