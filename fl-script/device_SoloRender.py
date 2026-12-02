# name=SoloRender Mix-stems
# url=https://github.com/DutchPuma
# supportedDevices=SoloRender
#
# Hoort bij de SoloRender-plugin (op de Master, modus Capture). Dit script is de "handen"
# van de plugin in FL Studio:
#   - geeft de namen en het gebruik van je mixer-inserts door aan de plugin
#   - hernoemt inserts als je dat in de plugin doet
#   - zet per stem de goede insert op solo (en bij "dry" zijn effecten tijdelijk uit)
#   - mute tijdelijk kanalen die rechtstreeks naar de Master gaan (bv. een beat)
#   - speelt het nummer af en stopt aan het eind (renderen in de VST, zonder File > Export)
#
# Plugin en script praten via korte SysEx-berichten over de MIDI-poort "SoloRender" die de
# plugin zelf aanmaakt. Door "supportedDevices" hierboven koppelt FL dit script daar vanzelf
# aan. (Werkt ook met een IAC-bus, als je die met de hand aan dit script koppelt.)
#
# Installeren: zie INSTALL-FL-SCRIPT.md (of dubbelklik "Installeer FL-script.command").

import channels
import device
import mixer
import plugins
import transport

VERSION = "4"
PLUGIN_NAME = "SoloRender"
PARAM_NAME = "Solo insert"
MAX_INSERTS = 500

TO_SCRIPT = 1
TO_PLUGIN = 2

_slot = -1            # slot van SoloRender op de Master
_param = -1           # index van de parameter "Solo insert"
_ticks = 0
_busy = False

_bridge_seen = -100000     # tick van het laatste bericht van de plugin
_token = None              # laatst toegepaste SET
_applied_solo = None       # insert die nu solo staat (0 = niets)
_dry_track = 0             # insert waarvan wij de effecten hebben uitgezet
_dry_restore = None        # stand van de effecten vooraf
_muted_direct = []         # kanalen die wij tijdelijk gemute hebben
_keep_muted = []           # inserts die wij voor de referentie-mix gemute hebben
_keep_applied = ""         # huidige keep-lijst ("2-5,7"), leeg = niets

_rendering = False         # wij spelen af voor een opname in de VST
_render_started = 0
_last_pos = 0.0

_sent = {}                 # insert -> laatst verstuurde (naam, used, fx)
_usage = {}                # insert -> (used, hasfx), af en toe opnieuw berekend
_usage_tick = -100000


# ----------------------------------------------------------------------------- berichten

def _encode(direction, fields):
    out = [0xF0, 0x7D, 0x53, 0x52, direction]
    for i, f in enumerate(fields):
        if i:
            out.append(ord('|'))
        for b in str(f).encode('utf-8'):
            if 0x20 <= b < 0x7F and b != ord('|') and b != ord('~'):
                out.append(b)
            else:
                out.append(ord('~'))
                out.extend(ord(c) for c in "%02X" % b)
    out.append(0xF7)
    return bytes(out)


def _decode(data):
    data = bytes(data)
    if data[:1] == b'\xF0':
        data = data[1:]
    if len(data) < 4 or data[0] != 0x7D or data[1] != 0x53 or data[2] != 0x52:
        return None, None
    direction = data[3]
    raw = bytearray()
    i = 4
    fields = []
    while i < len(data):
        b = data[i]
        if b == 0xF7:
            break
        if b == ord('|'):
            fields.append(raw.decode('utf-8', 'replace'))
            raw = bytearray()
        elif b == ord('~') and i + 2 < len(data):
            try:
                raw.append(int(bytes(data[i + 1:i + 3]).decode('ascii'), 16))
                i += 2
            except Exception:
                raw.append(b)
        else:
            raw.append(b)
        i += 1
    fields.append(raw.decode('utf-8', 'replace'))
    return direction, fields


def _send(*fields):
    try:
        device.midiOutSysex(_encode(TO_PLUGIN, fields))
    except Exception as e:
        print("SoloRender: kon niets naar de plugin sturen:", e)


def _bridge_alive():
    return _ticks - _bridge_seen < 200      # ~4 s


# ----------------------------------------------------------------------------- mixer

def _insert_range():
    # 0 = Master, de laatste is "Current"
    return range(1, max(1, mixer.trackCount() - 1))


def _scan_usage():
    """Welke inserts krijgen geluid (kanalen) en welke hebben effecten. Niet elke tik:
    dit zijn honderden API-aanroepen."""
    global _usage, _usage_tick
    _usage_tick = _ticks
    fed = set()
    try:
        for c in range(channels.channelCount()):
            try:
                fed.add(channels.getTargetFxTrack(c))
            except Exception:
                pass
    except Exception:
        pass

    usage = {}
    for i in _insert_range():
        hasfx = False
        for s in range(10):
            try:
                if plugins.isValid(i, s):
                    hasfx = True
                    break
            except Exception:
                break
        usage[i] = (i in fed, hasfx)
    _usage = usage


def _send_tracks(full):
    if full or _ticks - _usage_tick > 500:
        _scan_usage()
    changed = 0
    for i in _insert_range():
        try:
            name = mixer.getTrackName(i).replace("\n", " ").strip()
        except Exception:
            continue
        fed, hasfx = _usage.get(i, (False, False))
        used = fed or hasfx or not name.lower().startswith("insert ")
        info = (name, used, hasfx)
        if full or _sent.get(i) != info:
            _sent[i] = info
            _send("T", i, name, 1 if used else 0, 1 if hasfx else 0)
            changed += 1
    if full:
        _send("TE", len(list(_insert_range())))


def _set_solo(target):
    """Alleen `target` solo; 0 = niets solo (en alles weer zoals het was)."""
    for i in range(1, mixer.trackCount()):
        should = (i == target)
        if bool(mixer.isTrackSolo(i)) != should:
            mixer.soloTrack(i)          # wisselt aan/uit
    _mute_direct_to_master(target > 0)


def _mute_direct_to_master(on):
    """Solo op een insert zet niets stil wat rechtstreeks op de Master binnenkomt (bv. een
    beat). Die kanalen muten we tijdens een stem en zetten we daarna precies terug."""
    global _muted_direct
    if on:
        if _muted_direct:
            return
        for c in range(channels.channelCount()):
            try:
                if channels.getTargetFxTrack(c) == 0 and not channels.isChannelMuted(c):
                    channels.muteChannel(c)
                    _muted_direct.append(c)
            except Exception:
                continue
    else:
        for c in _muted_direct:
            try:
                if channels.isChannelMuted(c):
                    channels.muteChannel(c)
            except Exception:
                continue
        _muted_direct = []


def _set_dry(target):
    """Effecten van `target` tijdelijk uit (0 = vorige terugzetten)."""
    global _dry_track, _dry_restore
    if _dry_track and _dry_track != target:
        try:
            mixer.enableTrackSlots(_dry_track, True if _dry_restore is None else bool(_dry_restore))
        except Exception as e:
            print("SoloRender: effecten terugzetten lukte niet:", e)
        _dry_track, _dry_restore = 0, None
    if target and _dry_track != target:
        try:
            _dry_restore = mixer.isTrackSlotsEnabled(target)
        except Exception:
            _dry_restore = True
        try:
            mixer.enableTrackSlots(target, False)
            _dry_track = target
        except Exception as e:
            print("SoloRender: effecten uitzetten lukte niet (FL-versie?):", e)


def _parse_list(text):
    """'2-5,7' -> {2,3,4,5,7}"""
    out = set()
    for part in (text or "").split(","):
        part = part.strip()
        if not part:
            continue
        try:
            if "-" in part:
                a, b = part.split("-", 1)
                out.update(range(int(a), int(b) + 1))
            else:
                out.add(int(part))
        except ValueError:
            continue
    return out


def _routed(src, dst):
    try:
        return bool(mixer.getRouteSendActive(src, dst))
    except Exception:
        return False


def _keep_closure(selected):
    """De gekozen inserts plus wat ze nodig hebben: bronnen die erin uitkomen (als een
    gekozen insert een bus is) en de bussen/sends waar ze heen gaan. Andere bronnen van
    die bussen blijven stil (dus bij alleen de kick niet de hele drumbus)."""
    inserts = list(_insert_range())
    keep = set(t for t in selected if t in inserts)
    # stroomopwaarts: alleen vanaf de gekozen inserts
    todo = list(keep)
    while todo:
        k = todo.pop()
        for i in inserts:
            if i not in keep and _routed(i, k):
                keep.add(i)
                todo.append(i)
    # stroomafwaarts: bussen en sends
    todo = list(keep)
    while todo:
        k = todo.pop()
        for i in inserts:
            if i not in keep and _routed(k, i):
                keep.add(i)
                todo.append(i)
    return keep


def _set_keep(text):
    """Referentie-mix van alleen de gekozen inserts: de rest tijdelijk muten
    (en kanalen die rechtstreeks op de Master staan). Leeg = alles terugzetten."""
    global _keep_muted, _keep_applied
    if text == _keep_applied:
        return
    # eerst terugzetten wat wij gemute hadden
    for i in _keep_muted:
        try:
            if mixer.isTrackMuted(i):
                mixer.muteTrack(i, 0)
        except Exception:
            continue
    _keep_muted = []
    _keep_applied = text
    if not text:
        if not _applied_solo:
            _mute_direct_to_master(False)
        return
    keep = _keep_closure(_parse_list(text))
    for i in _insert_range():
        if i in keep:
            continue
        try:
            if not mixer.isTrackMuted(i):
                mixer.muteTrack(i, 1)
                _keep_muted.append(i)
        except Exception:
            continue
    _mute_direct_to_master(True)
    print("SoloRender: referentie-mix van inserts", sorted(keep))


def _apply(solo, dry):
    global _applied_solo
    _set_dry(solo if (dry and solo > 0) else 0)
    if solo != _applied_solo:
        _set_solo(solo)
        _applied_solo = solo
        print("SoloRender: " + ("insert %d solo%s" % (solo, " (dry)" if dry else "") if solo else "geen solo (hele mix)"))


def _play(from_start):
    try:
        if transport.getLoopMode() == 0:      # 0 = pattern, 1 = song
            transport.setLoopMode()
    except Exception:
        pass
    if from_start:
        if transport.isPlaying():
            transport.stop()
        transport.setSongPos(0.0)
    if not transport.isPlaying():
        transport.start()


# ----------------------------------------------------------------------------- plugin

def _find_plugin():
    """Zoek SoloRender in de effect-slots van de Master (fallback zonder bridge)."""
    global _slot, _param
    _slot, _param = -1, -1
    for slot in range(10):
        try:
            if not plugins.isValid(0, slot):
                continue
            if PLUGIN_NAME.lower() not in plugins.getPluginName(0, slot).lower():
                continue
            for p in range(plugins.getParamCount(0, slot)):
                if plugins.getParamName(p, 0, slot).strip().lower() == PARAM_NAME.lower():
                    _slot, _param = slot, p
                    return
        except Exception:
            continue


def _handle(fields):
    global _bridge_seen, _token, _rendering, _render_started, _last_pos
    _bridge_seen = _ticks
    cmd = fields[0] if fields else ""

    if cmd in ("HELLO", "GET"):
        _send("HI", VERSION)
        _sent.clear()
        _send_tracks(True)

    elif cmd == "REN" and len(fields) >= 3:
        try:
            idx = int(fields[1])
            mixer.setTrackName(idx, fields[2])
            _send_tracks(False)
        except Exception as e:
            print("SoloRender: hernoemen lukte niet:", e)

    elif cmd == "SET" and len(fields) >= 6:
        # SET | solo | dry | transport (0 niets, 1 speel, 2 vanaf begin, 3 stop) | render | token
        token = fields[5]
        if token == _token:
            return
        _token = token
        try:
            solo, dry, tr, render = int(fields[1]), int(fields[2]), int(fields[3]), int(fields[4])
        except ValueError:
            return
        if tr == 3 and transport.isPlaying():
            transport.stop()
        _apply(solo, dry)
        _set_keep(fields[6] if len(fields) >= 7 else "")
        if tr in (1, 2):
            _play(tr == 2)
            _rendering = render == 1
            _render_started = _ticks
            _last_pos = 0.0
        else:
            _rendering = False

    elif cmd == "PING":
        _send("HB", 1 if transport.isPlaying() else 0, int(transport.getSongPos() * 1000))


def _watch_render():
    """Tijdens renderen in de VST: stop aan het eind van het nummer en meld het."""
    global _rendering, _last_pos
    if not _rendering:
        return
    playing = transport.isPlaying()
    if not playing:
        if _ticks - _render_started > 40:          # ~0,8 s: iemand drukte op stop
            _rendering = False
            _send("STOPPED")
        return
    pos = transport.getSongPos()
    wrapped = pos < _last_pos - 0.2                # song-modus springt terug naar 0
    if pos >= 0.9995 or wrapped:
        transport.stop()
        _rendering = False
        _send("END")
    _last_pos = pos


def _param_fallback():
    """Zonder bridge: lees "Solo insert" van de plugin (de oude manier)."""
    if _slot < 0 or _ticks % 100 == 0:
        if _slot < 0 or not plugins.isValid(0, _slot):
            _find_plugin()
        if _slot < 0:
            return
    try:
        target = int(round(plugins.getParamValue(_param, 0, _slot) * MAX_INSERTS))
    except Exception:
        _find_plugin()
        return
    _apply(target, 0)


# ----------------------------------------------------------------------------- FL callbacks

def OnInit():
    _find_plugin()
    print("SoloRender Mix-stems v%s: %s" % (VERSION, "plugin gevonden op de Master" if _slot >= 0
                                            else "nog geen SoloRender op de Master"))
    _send("HI", VERSION)


def OnSysEx(event):
    direction, fields = _decode(event.sysex)
    if direction is None:
        return
    event.handled = True
    if direction == TO_SCRIPT and fields:
        _handle(fields)


def _tick():
    global _ticks, _busy
    if _busy:
        return
    _busy = True
    try:
        _ticks += 1
        _watch_render()
        # Alleen via berichten van de plugin. (Geen terugval op de parameter meer: met de eigen
        # poort is de verbinding er altijd, en een tweede script-instantie op een andere poort
        # mag niets aan de solo's veranderen.)
        if _bridge_alive() and _ticks % 100 == 0:
            _send_tracks(False)
    finally:
        _busy = False


def OnIdle():
    _tick()


def OnRefresh(flags):
    _tick()


def OnDeInit():
    global _rendering
    _rendering = False
    try:
        _set_dry(0)
        _set_keep("")
        if _applied_solo:
            _set_solo(0)
    except Exception:
        pass
