"""Run the radio decisions of the 1.0 US executable in Unicorn for tests/radio_comparison.cpp.

The functions run as they are on the real CAERadioTrackManager (0x8CB6F8) and its history arrays;
what they call outside the radio is recorded or answered instead of run:
  CRT rand (0x821B1E) is the MSVC generator from the case's seed, so CAEAudioUtility's
  GetRandomNumberInRange and ResolveProbability run on it; the hardware track stream
  (PlayTrack P:, StopTrack S:, SetBassSetting B:, GetActiveTrackID, GetPlayingTrackID,
  GetTrackLengthMs), CAudioEngine::ReportFrontendAudioEvent (E:event), CWeather::ForecastWeather
  (F:weather,hours), CGameLogic::LaRiotsActiveHere, the cutscene and ambience track queries,
  the player's vehicle audio settings for the radio, CPad 0's NextStationJustUp / LastStationJustUp,
  CWorld::FindPlayerVehicle, and for the station name GetRadioStationName (G:id), CFont's setters
  (scale C:, colour from CHudColours::GetRGB H:index) and PrintString (T:x,y).

Cases:
  key     GetRadioStationNameKey (0x4E8380) for ids -2..15.
  seq     Reset (0x4E7F80), StartRadio (0x4EB3C0) for a station, the queue played on through
          CheckForTrackConcatenation (0x4EA930) with the history Service would add, then StopRadio
          (0x4E9820) and StartRadio again after some time: TrackRadioStation (0x4EAC30) or new
          tracks (ChooseTracksForStation 0x4EB180, QueueUpTracksForStation 0x4EA670 and the
          Choose*Index functions), over seeds, stations, game hours, areas, riots, forecasts and
          the special DJ banter state.
  retune  CheckForStationRetune (0x4EB660) frame by frame with next / previous presses and script
          requests (RetuneRadio 0x4E8290), the radio type of the car and the camera speed; between
          frames the harness does what Service and the stream would: a stopping radio stops, a
          requested station starts.
  name    DisplayRadioStationName (0x4E9E50) over pauses, widescreen, replay, car, radio type,
          pending retunes, times and screen sizes.
  wait    Service (0x4EB9A0) of a station waiting for its stream (mode 1) with the stream's codes
          -8, -7, -6 and -1 and the track it reports playing, then the Service after it (bug 69:
          a track the stream cannot open is replaced by an advert, 0x4EBB73);
          CheckForMissionStatsChanges (0x4E8410) is answered with nothing changed.
  stats   CheckForMissionStatsChanges (0x4E8410) itself frame by frame over the clock and the
          mission stats it reads (CStats::GetStatValue 0x558E40 runs on the stat arrays): when a
          special DJ banter is armed and when it runs out.
  user    CAEUserRadioTrackManager::SelectUserTrackIndex (0x4F3250) over track counts, play modes
          (CMenuManager::m_nRadioMode 0xBA67F8) and the last index (0xBA67F4).
  ucat    seq for the station of user tracks (12) with user tracks and the play mode changing
          between concatenations (CheckForTrackConcatenation's mode branch 0x4EA950).
  uretune retune with user tracks, so that station 12 is tuned instead of skipped.
  duck    UpdateRadioVolumes (0x4EA010) frame by frame (bug 236): the volume it gives the radio channel
          (CAEAudioHardware::SetChannelVolume V:volume) and the ducked volume and fade rate after it
          (K:), over the master effects and music volumes (the hardware's fields), pauses, slow
          motion, widescreen, bass, CAEPedSpeechAudioEntity::s_bForceAudible (0xB613E4) and mission
          audio slots 0 and 1 (IsMissionAudioSampleFinished, GetMissionAudioEvent and
          GetMissionAudioPosition answered per frame; CAEAudioEnvironment::GetPositionRelativeToCamera
          answers the frame's offset, CVector::Magnitude runs).
  stop    StopRadio (0x4E9820) from any mode, with and without the car's settings, in and out of
          the pause (duringPause or not), with retunes, requests and flags pending: what it clears
          whether or not a stream ran (0x4E9C9F) and what it writes into the car (R:station,bass).
  car     StartRadio for a vehicle (0x4EB550): the radio types, and the station of the last car
          carried over within a minute and five game hours (the hours across a month boundary).
  talk    ChooseMusicTrackIndex (0x4EA270) for WCTR (11), that is ChooseTalkRadioShow (0x4E8E40),
          over the mission stats that decide the shows on (GetStatValue runs on the stat
          arrays), each pick added to the history (W:show).
  begin   Service (0x4EB9A0) with the stream stopped and a station requested: radio off or a
          station, a car of each radio type or none, bass enhance (0x4EBA0E..0x4EBB1A).

Between calls the harness writes the same fields on both sides (D: dumps of the manager follow
each step). Only generated oracle data is written.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct

from prepare_collision_oracle import EXE_HASH, Oracle
from unicorn import UC_HOOK_CODE, __version__ as UNICORN_VERSION
from unicorn.x86_const import UC_X86_REG_EAX, UC_X86_REG_ECX, UC_X86_REG_EIP, UC_X86_REG_ESP

MANAGER = 0x8CB6F8
RESET = 0x4E7F80
RETUNE_RADIO = 0x4E8290
GET_KEY = 0x4E8380
ADD_MUSIC = 0x4E96C0
ADD_IDENT = 0x4E9720
ADD_ADVERT = 0x4E9760
ADD_DJ = 0x4E97B0
STOP_RADIO = 0x4E9820
DISPLAY_NAME = 0x4E9E50
CHECK_CONCATENATION = 0x4EA930
START_RADIO = 0x4EB3C0
CHECK_RETUNE = 0x4EB660
SERVICE = 0x4EB9A0
MISSION_STATS = 0x4E8410

RAND = 0x821B1E
PLAY_TRACK = 0x4D8F10
STOP_TRACK = 0x4D8F50
GET_LENGTH = 0x4D8F70
GET_ACTIVE = 0x4D8F80
GET_PLAYING = 0x4D8F90
SET_BASS = 0x4D94A0
FRONTEND = 0x506EA0
CUTSCENE_STATUS = 0x507160
AMBIENCE_ACTIVE = 0x507210
RADIO_SETTINGS = 0x4F4ED0
GET_PAD = 0x53FB70
NEXT_STATION = 0x5405B0
LAST_STATION = 0x5405E0
FIND_PLAYER_VEHICLE = 0x56E0D0
RIOTS = 0x441C10
FORECAST = 0x72A590
STATION_NAME = 0x4E9E10
GET_RGB = 0x58FEA0
FONT_STYLE, FONT_JUSTIFY, FONT_BACKGROUND, FONT_SCALE = 0x719490, 0x719600, 0x7195C0, 0x719380
FONT_PROPORTIONAL, FONT_ORIENTATION, FONT_WRAP, FONT_EDGE = 0x7195B0, 0x719610, 0x7194F0, 0x719590
FONT_DROP, FONT_COLOUR, FONT_PRINT, FONT_DRAW = 0x719510, 0x719430, 0x71A700, 0x71A210
UPDATE_VOLUMES = 0x4EA010
START_RADIO_CAR = 0x4EB550
CHOOSE_MUSIC = 0x4EA270
# The stats ChooseTalkRadioShow reads: the cities passed and missions 302..326.
TALK_STATS = (181,) + tuple(range(302, 327))
SET_CHANNEL_VOLUME = 0x4D8870
MISSION_FINISHED, MISSION_EVENT, MISSION_POSITION = 0x5072C0, 0x5072D0, 0x5072E0
RELATIVE_TO_CAMERA = 0x4D80B0
AMBIENCE_RADIO = 0x507280
# Bytes of arguments each hooked function removes (cdecl ones none).
HOOKS = {RAND: 0, PLAY_TRACK: 0x18, STOP_TRACK: 0, GET_LENGTH: 0, GET_ACTIVE: 0, GET_PLAYING: 0, SET_BASS: 8,
         FRONTEND: 12, CUTSCENE_STATUS: 0, AMBIENCE_ACTIVE: 0, RADIO_SETTINGS: 0, GET_PAD: 0, NEXT_STATION: 0,
         LAST_STATION: 0, FIND_PLAYER_VEHICLE: 0, RIOTS: 0, FORECAST: 0, STATION_NAME: 4, GET_RGB: 8,
         FONT_STYLE: 0, FONT_JUSTIFY: 0, FONT_BACKGROUND: 0, FONT_SCALE: 0, FONT_PROPORTIONAL: 0,
         FONT_ORIENTATION: 0, FONT_WRAP: 0, FONT_EDGE: 0, FONT_DROP: 0, FONT_COLOUR: 0, FONT_PRINT: 0,
         FONT_DRAW: 0, MISSION_STATS: 0, SET_CHANNEL_VOLUME: 0x10, MISSION_FINISHED: 4, MISSION_EVENT: 4,
         MISSION_POSITION: 4, RELATIVE_TO_CAMERA: 0, AMBIENCE_RADIO: 0}

TIME_MS = 0xB7CB84
TIME_PAUSE_MS = 0xB7CB7C
USER_PAUSE = 0xB7CB49
CODE_PAUSE = 0xB7CB48
HOURS = 0xB70153
DAYS = 0xB70154
MONTH = 0xB70155
AREA = 0xB72914
CAMERA_SPEED = 0xB6F14C
WIDESCREEN = 0xB6F065
REPLAY_MODE = 0xA43088
SPECIAL_INDEX = 0xB62C72
STATS_STATICS = 0xB62C58  # 0xB62C58..0xB62C73: CheckForMissionStatsChanges' state and the special banter
STAT_INTS = 0xB78E20      # CStats::StatTypesInt as GetStatValue indexes it (id * 4)
MISSION_STATS_READ = (181, 327, 328, 329, 318, 320, 330, 331, 332, 333, 311, 323, 308, 310, 335, 336, 337, 302, 338,
                      339, 340, 341, 342)
USER_TRACKS = 0xB6B970
SELECT_USER_TRACK = 0x4F3250
USER_TRACK_INDEX = 0xBA67F4
SPECIAL_PENDING = 0xB62C73
USER_TRACK_COUNT = 0xB6B976
USER_TRACK_FLAG = 0xBA67F8
SCREEN_WIDTH = 0xC17044
SCREEN_HEIGHT = 0xC17048
DJ_HISTORY, ADVERT_HISTORY, IDENT_HISTORY, MUSIC_HISTORY = 0xB61D78, 0xB620C0, 0xB62980, 0xB62B40

HARDWARE = 0xB5F8B8        # CAEAudioHardware: master music +0x410, effects +0x414
FORCE_AUDIBLE = 0xB613E4   # CAEPedSpeechAudioEntity::s_bForceAudible
TIME_SCALE = 0xB7CB64      # CTimer::ms_fTimeScale (slow motion below 1)

REQUESTED, ACTIVE, STATES = 0x88, 0xC4, 0x100
STATIONS = 14
# The weathers ChooseDJBanterIndex asks CWeather::ForecastWeather about.
FORECAST_WEATHERS = (16, 8, 0, 2, 13, 6, 11, 17, 9)


def f32(value):
    return struct.unpack('<I', struct.pack('<f', value))[0]


def hexf(bits):
    return f'{bits:08x}'


class RadioOracle(Oracle):
    def __init__(self, executable):
        super().__init__(executable)
        self.settings = self.alloc(bytes(0x40))
        self.pad = self.alloc(bytes(0x200))
        self.text = self.alloc(b'NAME\0\0\0\0')
        self.colour = self.alloc(bytes(16))
        self.key_buffer = self.alloc(bytes(16))
        self.position = self.alloc(bytes(16))
        self.state = {}
        self.calls = []
        for address in HOOKS:
            self.uc.hook_add(UC_HOOK_CODE, self.hook, begin=address, end=address)

    # --- hooks -----------------------------------------------------------------------------
    def hook(self, uc, address, size, _):
        s = self.state
        if address == MISSION_STATS and s.get('run_stats'):
            return
        sp = uc.reg_read(UC_X86_REG_ESP)
        args = self.read(sp + 4, '<6I')
        result = 0
        if address == RAND:
            s['rand'] = (s['rand'] * 214013 + 2531011) & 0xFFFFFFFF
            result = (s['rand'] >> 16) & 0x7FFF
        elif address == PLAY_TRACK:
            self.calls.append('P:' + ','.join(map(str, (
                args[0], struct.unpack('<i', struct.pack('<I', args[1]))[0], args[2], args[3] & 0xFF,
                args[4] & 0xFF, args[5] & 0xFF))))
        elif address == STOP_TRACK:
            self.calls.append('S:')
        elif address == SET_BASS:
            self.calls.append(f'B:{struct.unpack("<b", bytes([args[0] & 0xFF]))[0]},{hexf(args[1])}')
        elif address == GET_ACTIVE:
            result = s['active_track'] & 0xFFFFFFFF
        elif address == GET_PLAYING:
            result = s['playing_track'] & 0xFFFFFFFF
        elif address == GET_LENGTH:
            result = s['track_length'] & 0xFFFFFFFF
        elif address == FRONTEND:
            self.calls.append(f'E:{args[0]}')
        elif address in (CUTSCENE_STATUS, AMBIENCE_ACTIVE):
            result = 0
        elif address == RIOTS:
            result = int(s['riots'])
        elif address == RADIO_SETTINGS:
            result = self.settings if s['vehicle_type'] is not None else 0
        elif address == GET_PAD:
            result = self.pad
        elif address == NEXT_STATION:
            result = int(s['press'] == 'n')
        elif address == LAST_STATION:
            result = int(s['press'] == 'l')
        elif address == FIND_PLAYER_VEHICLE:
            result = 0x2000 if s['in_vehicle'] else 0
        elif address == FORECAST:
            weather = struct.unpack('<i', struct.pack('<I', args[0]))[0]
            self.calls.append(f'F:{weather},{args[1]}')
            result = int(weather in FORECAST_WEATHERS and bool(s['forecast'] >> FORECAST_WEATHERS.index(weather) & 1))
        elif address == STATION_NAME:
            self.calls.append(f'G:{struct.unpack("<i", struct.pack("<I", args[0]))[0]}')
            result = self.text
        elif address == GET_RGB:
            self.calls.append(f'H:{args[1]}')
            self.uc.mem_write(args[0], bytes([1, 2, 3, 255]))
            result = args[0]
        elif address == FONT_SCALE:
            self.calls.append(f'C:{hexf(args[0])},{hexf(args[1])}')
        elif address == FONT_PRINT:
            self.calls.append(f'T:{hexf(args[0])},{hexf(args[1])}')
        elif address == SET_CHANNEL_VOLUME:
            if s.get('slots') is not None:
                self.calls.append(f'V:{hexf(args[2])}')
        elif address in (MISSION_FINISHED, MISSION_EVENT, MISSION_POSITION):
            index = args[0] & 0xFF
            slot = s['slots'][index] if s.get('slots') is not None and index < 2 else None
            if address == MISSION_FINISHED:
                result = int(slot is None)
            elif address == MISSION_EVENT:
                result = (slot[0] if slot else -1) & 0xFFFFFFFF
            else:
                result = self.position if slot and slot[1] is not None else 0
                if result:
                    s['relative'] = slot[1]
        elif address == RELATIVE_TO_CAMERA:
            self.uc.mem_write(args[0], struct.pack('<3I', *s['relative']))
            result = args[0]
        elif address == AMBIENCE_RADIO:
            result = 0
        uc.reg_write(UC_X86_REG_EAX, result)
        uc.reg_write(UC_X86_REG_ESP, sp + 4 + HOOKS[address])
        uc.reg_write(UC_X86_REG_EIP, self.read(sp, '<I')[0])

    # --- memory ----------------------------------------------------------------------------
    def u8(self, address, value):
        self.uc.mem_write(address, struct.pack('<B', value & 0xFF))

    def i32(self, address, value):
        self.uc.mem_write(address, struct.pack('<I', value & 0xFFFFFFFF))

    def get(self, address, fmt):
        return self.read(address, fmt)

    def world(self, c):
        self.i32(TIME_MS, c['time'])
        self.i32(TIME_PAUSE_MS, c['time'])
        self.u8(USER_PAUSE, 0)
        self.u8(CODE_PAUSE, 0)
        self.u8(HOURS, c['hours'])
        self.u8(DAYS, c['days'])
        self.u8(MONTH, c['month'])
        self.i32(AREA, c['area'])
        self.uc.mem_write(CAMERA_SPEED, struct.pack('<f', c.get('camera', 0.0)))
        self.u8(WIDESCREEN, 0)
        self.u8(REPLAY_MODE, 0)
        self.uc.mem_write(USER_TRACK_COUNT, struct.pack('<H', c.get('count', 0)))
        self.u8(USER_TRACK_FLAG, c.get('mode', 0))
        self.i32(USER_TRACK_INDEX, c.get('index', 0))
        vtype = c.get('vehicle_type')
        self.uc.mem_write(self.settings, bytes(0x40))
        if vtype is not None:
            self.u8(self.settings + 0x1B, vtype)
            self.u8(self.settings + 0x1A, c['station'])

    def begin(self, c):
        self.state = {'rand': c['seed'], 'active_track': -1, 'playing_track': -1, 'track_length': 0,
                      'riots': c['riots'], 'forecast': c['forecast'], 'press': '', 'in_vehicle': True,
                      'vehicle_type': c.get('vehicle_type')}
        self.calls = []
        self.world(c)
        # The constructor's state (0x5B9390) before Reset: stopped, auto retune, bass enhance.
        self.uc.mem_write(MANAGER, bytes(0x370))
        self.i32(MANAGER + 0x68, 7)
        self.call(RESET, ecx=MANAGER)
        # Reset sets the special banter to none (3, -1); a case sets its own after it.
        self.u8(SPECIAL_PENDING, c['pending'])
        self.u8(SPECIAL_INDEX, c['special'])

    def call_m(self, address, *args):
        return self.call(address, *args, ecx=MANAGER)

    def next_rand(self):
        return ((self.state['rand'] * 214013 + 2531011) & 0xFFFFFFFF) >> 16 & 0x7FFF

    # --- dumps -----------------------------------------------------------------------------
    def settings_dump(self, base):
        b = MANAGER + base
        queue = self.get(b, '<5i')
        curr, prev, play, length = self.get(b + 0x14, '<4i')
        flags, station, bass = self.get(b + 0x24, '<3b')
        gain, = self.get(b + 0x28, '<I')
        types = self.get(b + 0x2C, '<5b')
        ctype, ptype = self.get(b + 0x31, '<2b')
        indices = self.get(b + 0x33, '<5b')
        cidx, pidx = self.get(b + 0x38, '<2b')
        return ','.join(map(str, (*queue, curr, prev, play, length, flags, station, bass, hexf(gain), *types, ctype,
                                  ptype, *indices, cidx, pidx)))

    def manager_dump(self):
        m = MANAGER
        init, display, _, enabled, bass, pause, retune, auto = self.get(m, '<8B')
        fields = self.get(m + 0x50, '<5I')  # retuned, display time, saved time, retune started, play begin
        mode, listed, down, saved, menu, script = self.get(m + 0x68, '<6i')
        days, hours = self.get(m + 0x16, '<2b')
        return ','.join(map(str, (init, display, enabled, bass, pause, retune, auto, *fields, mode, listed, down, saved,
                                  menu, script, days, hours)))

    def station_dump(self, station):
        if not 0 <= station < STATIONS:
            return '-'
        b = MANAGER + STATES + station * 0x2C
        values = self.get(b, '<6i3i')
        types = self.get(b + 0x24, '<3b')
        days, hours = self.get(b + 0x27, '<2b')
        tracks, = self.get(MANAGER + 0x8 + station, '<B')
        listen, = self.get(MANAGER + 0x18 + station * 4, '<i')
        music = self.get(MUSIC_HISTORY + station * 20, '<20b')
        ident = self.get(IDENT_HISTORY + station * 32, '<8i')
        advert = self.get(ADVERT_HISTORY + station * 160, '<40i')
        dj = self.get(DJ_HISTORY + station * 60, '<15i')
        return ','.join(map(str, (*values, *types, days, hours, tracks, listen, *music, *ident, *advert, *dj)))

    def dump(self, station):
        self.calls.append('D:' + '|'.join((self.manager_dump(), self.settings_dump(REQUESTED),
                                           self.settings_dump(ACTIVE), self.station_dump(station))))

    # --- harness steps (tests/radio_comparison.cpp does the same on the port) ---------------
    def activate(self, time):
        """What Service does when the requested station starts: active = requested, playing."""
        self.uc.mem_write(MANAGER + ACTIVE, bytes(self.uc.mem_read(MANAGER + REQUESTED, 0x3C)))
        self.u8(MANAGER, 0)
        self.i32(MANAGER + 0x68, 2)
        self.i32(MANAGER + 0x60, time)

    def start_requested(self, time):
        """Service with the radio stopped and a station requested: radio off only takes the
        settings; another station starts (and the stream reports it playing)."""
        requested, = self.get(MANAGER + REQUESTED + 0x25, '<b')
        if requested == 13:
            self.uc.mem_write(MANAGER + ACTIVE, bytes(self.uc.mem_read(MANAGER + REQUESTED, 0x3C)))
            self.u8(MANAGER, 0)
        else:
            self.activate(time)

    def add_history(self, station):
        """Service's Playing branch for the track at the head of the active queue."""
        queue, = self.get(MANAGER + ACTIVE, '<i')
        kind, = self.get(MANAGER + ACTIVE + 0x2C, '<b')
        index, = self.get(MANAGER + ACTIVE + 0x33, '<b')
        if kind in (3, 4, 5, 7):
            self.call_m(ADD_MUSIC, station, index & 0xFF)
        elif kind == 1:
            self.call_m(ADD_ADVERT, station, queue & 0xFFFFFFFF)
        elif kind == 2:
            self.call_m(ADD_DJ, station, queue & 0xFFFFFFFF)
        elif kind == 0:
            self.call_m(ADD_IDENT, station, queue & 0xFFFFFFFF)
        self.u8(MANAGER + ACTIVE + 0x31, kind)
        self.u8(MANAGER + ACTIVE + 0x38, index)

    def set_time(self, c, time):
        c['time'] = time
        self.i32(TIME_MS, time)
        self.i32(TIME_PAUSE_MS, time)

    # --- cases -----------------------------------------------------------------------------
    def key(self, station):
        self.uc.mem_write(self.key_buffer, bytes(16))
        self.call(GET_KEY, station & 0xFFFFFFFF, self.key_buffer)
        return [station, '|', bytes(self.uc.mem_read(self.key_buffer, 16)).split(b'\0')[0].decode()]

    def seq(self, c):
        self.begin(c)
        station = c['station']
        self.dump(station)
        self.call_m(START_RADIO, station, c['bass'], f32(c['gain']), 0)
        self.dump(station)
        self.activate(c['time'])
        for step in range(c['steps']):
            self.add_history(station)
            nxt, = self.get(MANAGER + ACTIVE + 4, '<i')
            self.state['active_track'] = nxt
            self.call_m(CHECK_CONCATENATION)
            self.dump(station)
            self.set_time(c, c['time'] + 1000)
        # Leave the station mid-track and come back.
        queue, = self.get(MANAGER + ACTIVE, '<i')
        kind, = self.get(MANAGER + ACTIVE + 0x2C, '<b')
        self.i32(MANAGER + ACTIVE + 0x14, queue)
        self.i32(MANAGER + ACTIVE + 0x1C, c['stop_play'])
        self.i32(MANAGER + ACTIVE + 0x20, c['stop_length'])
        self.u8(MANAGER + ACTIVE + 0x31, kind)
        self.i32(MANAGER + 0x68, 2)
        self.call_m(STOP_RADIO, 0, 0)
        self.dump(station)
        self.set_time(c, c['time'] + c['away'])
        c['hours'] = (c['hours'] + c['away_hours']) % 24
        self.u8(HOURS, c['hours'])
        self.i32(MANAGER + 0x68, 7)
        self.u8(MANAGER, 0)
        self.call_m(START_RADIO, station, c['bass'], f32(c['gain']), int(c['skip']))
        self.dump(station)
        self.calls.append(f'N:{self.next_rand()}')
        return self.calls

    def retune(self, c, frames):
        self.begin(c)
        station = c['station']
        self.call_m(START_RADIO, station, 0, f32(0.0), 0)
        self.start_requested(c['time'])
        self.dump(station)
        for press, dt in frames:
            self.set_time(c, c['time'] + dt)
            self.state['press'] = press if press in ('n', 'l') else ''
            if press.startswith('s'):
                self.call_m(RETUNE_RADIO, int(press[1:]) & 0xFF)
            self.call_m(CHECK_RETUNE)
            self.dump(-1)
            mode, = self.get(MANAGER + 0x68, '<i')
            init, = self.get(MANAGER, '<B')
            if mode == 3:
                self.i32(MANAGER + 0x68, 7)
                mode = 7
            if init and mode == 7:
                self.start_requested(c['time'])
            self.calls.append('|')
        self.dump(-1)
        self.calls.append(f'N:{self.next_rand()}')
        return self.calls

    def wait(self, c):
        self.begin(c)
        station = c['station']
        self.call_m(START_RADIO, station, 0, f32(0.0), 0)
        self.start_requested(c['time'])
        self.i32(MANAGER + 0x68, 1)
        queue = self.get(MANAGER + ACTIVE, '<2i')
        if c['playing'] == 'head1':
            self.i32(MANAGER + ACTIVE + 4, -1)
        self.state['playing_track'] = {'next': queue[1], 'head': queue[0], 'head1': queue[0], 'none': -1,
                                       'other': 4321}[c['playing']]
        self.dump(station)
        self.call_m(SERVICE, c['code'] & 0xFFFFFFFF)
        self.dump(station)
        self.set_time(c, c['time'] + 33)
        self.call_m(SERVICE, 0xFFFFFFFF)
        self.dump(station)
        self.calls.append(f'N:{self.next_rand()}')
        return self.calls

    def stats(self, c):
        """CheckForMissionStatsChanges frame by frame: (hours, days, month, {stat: value}) each."""
        self.state = {'rand': 1}
        self.calls = []
        self.uc.mem_write(STATS_STATICS, bytes(c['statics']))
        for stat in MISSION_STATS_READ:
            self.i32(STAT_INTS + stat * 4, 0)
        self.state['run_stats'] = True
        for hours, days, month, values in c['frames']:
            self.u8(HOURS, hours)
            self.u8(DAYS, days)
            self.u8(MONTH, month)
            for stat, value in values.items():
                self.i32(STAT_INTS + stat * 4, value)
            self.call(MISSION_STATS)
            self.calls.append('X:' + ','.join(map(str, self.get(STATS_STATICS, '<28b'))))
        self.state['run_stats'] = False
        return self.calls

    def user(self, c):
        self.state = {'rand': c['seed']}
        self.calls = []
        self.uc.mem_write(USER_TRACK_COUNT, struct.pack('<H', c['count']))
        self.u8(USER_TRACK_FLAG, c['mode'])
        self.i32(USER_TRACK_INDEX, c['index'])
        for _ in range(c['picks']):
            picked = struct.unpack('<i', struct.pack('<I', self.call(SELECT_USER_TRACK, ecx=USER_TRACKS)))[0]
            index, = self.get(USER_TRACK_INDEX, '<i')
            self.calls.append(f'U:{picked},{index}')
        self.calls.append(f'N:{self.next_rand()}')
        return self.calls

    def ucat(self, c):
        """seq for station 12 with user tracks; the play mode of each step is set before it."""
        self.begin(c)
        station = 12
        self.dump(station)
        self.call_m(START_RADIO, station, 0, f32(0.0), 0)
        self.dump(station)
        self.activate(c['time'])
        for mode in c['modes']:
            self.u8(USER_TRACK_FLAG, mode)
            self.add_history(station)
            nxt, = self.get(MANAGER + ACTIVE + 4, '<i')
            self.state['active_track'] = nxt if c['advance'] else -1
            self.call_m(CHECK_CONCATENATION)
            self.dump(station)
            index, = self.get(USER_TRACK_INDEX, '<i')
            self.calls.append(f'U:{index}')
            self.set_time(c, c['time'] + 1000)
        queue, = self.get(MANAGER + ACTIVE, '<i')
        kind, = self.get(MANAGER + ACTIVE + 0x2C, '<b')
        self.i32(MANAGER + ACTIVE + 0x14, queue)
        self.i32(MANAGER + ACTIVE + 0x1C, c['stop_play'])
        self.i32(MANAGER + ACTIVE + 0x20, 200000)
        self.u8(MANAGER + ACTIVE + 0x31, kind)
        self.i32(MANAGER + 0x68, 2)
        self.call_m(STOP_RADIO, 0, 0)
        self.dump(station)
        self.set_time(c, c['time'] + c['away'])
        self.i32(MANAGER + 0x68, 7)
        self.u8(MANAGER, 0)
        self.call_m(START_RADIO, station, 0, f32(0.0), 0)
        self.dump(station)
        self.calls.append(f'N:{self.next_rand()}')
        return self.calls

    def name(self, c):
        self.state = {'rand': 1, 'press': '', 'in_vehicle': c['in_vehicle'], 'vehicle_type': c['vehicle_type'],
                      'active_track': -1, 'playing_track': -1, 'track_length': 0, 'riots': 0, 'forecast': 0}
        self.calls = []
        self.uc.mem_write(MANAGER, bytes(0x370))
        self.uc.mem_write(self.settings, bytes(0x40))
        if c['vehicle_type'] is not None:
            self.u8(self.settings + 0x1B, c['vehicle_type'])
        self.i32(TIME_MS, c['time'])
        self.u8(USER_PAUSE, c['user_pause'])
        self.u8(CODE_PAUSE, c['code_pause'])
        self.u8(WIDESCREEN, c['widescreen'])
        self.u8(REPLAY_MODE, c['replay'])
        self.i32(SCREEN_WIDTH, c['width'])
        self.i32(SCREEN_HEIGHT, c['height'])
        self.u8(MANAGER + 1, c['display'])
        self.i32(MANAGER + 0x54, c['display_time'])
        self.i32(MANAGER + 0x6C, c['listed'])
        self.i32(MANAGER + 0x70, c['down'])
        self.u8(MANAGER + REQUESTED + 0x25, c['requested'])
        self.call_m(DISPLAY_NAME)
        display, = self.get(MANAGER + 1, '<B')
        until, = self.get(MANAGER + 0x54, '<I')
        self.calls.append(f'M:{display},{until}')
        return self.calls


    def duck(self, c):
        """UpdateRadioVolumes frame by frame; each frame's mission audio slots are (event, relative
        offset bits or None for no position) or None for a finished sample."""
        self.state = {'rand': 1, 'press': '', 'in_vehicle': True, 'vehicle_type': None, 'active_track': -1,
                      'playing_track': -1, 'track_length': 0, 'riots': 0, 'forecast': 0, 'slots': [None, None]}
        self.calls = []
        self.uc.mem_write(MANAGER, bytes(0x370))
        self.u8(USER_PAUSE, c['pause'])
        self.u8(CODE_PAUSE, 0)
        self.u8(WIDESCREEN, c['widescreen'])
        self.i32(TIME_SCALE, c['time_scale'])
        self.i32(HARDWARE + 0x410, c['music'])
        self.i32(HARDWARE + 0x414, c['effects'])
        self.u8(FORCE_AUDIBLE, c['force'])
        self.u8(MANAGER + 3, c['enabled_in_pause'])
        self.u8(MANAGER + 4, c['bass_enhance'])
        self.u8(MANAGER + ACTIVE + 0x26, c['bass'])
        self.i32(MANAGER + 0x80, c['ducked'])
        self.i32(MANAGER + 0x84, c['rate'])
        for frame in c['frames']:
            self.state['slots'] = list(frame)
            self.call_m(UPDATE_VOLUMES)
            ducked, rate = self.get(MANAGER + 0x80, '<2I')
            self.calls.append(f'K:{hexf(ducked)},{hexf(rate)}')
        self.state['slots'] = None
        self.u8(FORCE_AUDIBLE, 0)
        self.u8(USER_PAUSE, 0)
        self.u8(WIDESCREEN, 0)
        self.i32(TIME_SCALE, f32(1.0))
        self.i32(HARDWARE + 0x410, 0)
        self.i32(HARDWARE + 0x414, 0)
        return self.calls

    def stop(self, c):
        self.begin(c)
        m = MANAGER
        self.i32(m + 0x68, c['mode'])
        self.u8(m, c['init'])
        self.i32(m + 0x6C, c['listed'])
        self.i32(m + 0x70, c['down'])
        self.i32(m + 0x7C, c['script'])
        self.i32(m + 0x78, c['menu'])
        self.i32(m + 0x5C, c['started'])
        self.u8(m + 1, c['display'])
        self.u8(m + 6, c['just'])
        self.u8(m + 3, c['enabled'])
        self.u8(m + ACTIVE + 0x25, c['active'])
        self.i32(m + ACTIVE + 0x1C, 1000)
        self.i32(m + ACTIVE + 0x20, 9000)
        self.u8(m + ACTIVE + 0x31, 4)
        self.u8(USER_PAUSE, c['pause'])
        self.u8(self.settings + 0x1A, 7)
        self.u8(self.settings + 0x6, 0)
        self.call_m(STOP_RADIO, self.settings if c['car'] else 0, c['during'])
        self.u8(USER_PAUSE, 0)
        self.dump(c['active'])
        station, = self.get(self.settings + 0x1A, '<b')
        bass, = self.get(self.settings + 0x6, '<b')
        self.calls.append(f'R:{station},{bass}')
        self.calls.append(f'N:{self.next_rand()}')
        return self.calls

    def car(self, c):
        self.begin(c)
        m = MANAGER
        self.u8(self.settings + 0x6, c['bass'])
        self.uc.mem_write(self.settings + 0x8, struct.pack('<f', c['factor']))
        self.u8(m + 7, c['auto'])
        self.i32(m + 0x74, c['saved'])
        self.i32(m + 0x58, c['saved_time'])
        self.u8(m + 0x16, c['saved_days'])
        self.u8(m + 0x17, c['saved_hours'])
        self.call_m(START_RADIO_CAR, self.settings)
        self.dump(-1)
        self.calls.append(f'N:{self.next_rand()}')
        return self.calls

    def talk(self, c):
        self.begin(c)
        for stat in TALK_STATS:
            self.i32(STAT_INTS + stat * 4, c['stats'].get(stat, 0))
        for _ in range(c['picks']):
            show = struct.unpack('<b', bytes([self.call_m(CHOOSE_MUSIC, 11) & 0xFF]))[0]
            self.calls.append(f'W:{show}')
            self.call_m(ADD_MUSIC, 11, show & 0xFF)
        for stat in TALK_STATS:
            self.i32(STAT_INTS + stat * 4, 0)
        self.dump(11)
        self.calls.append(f'N:{self.next_rand()}')
        return self.calls

    def begin_service(self, c):
        self.begin(c)
        self.u8(MANAGER + 4, c['enhance'])
        self.call_m(START_RADIO, c['station'] & 0xFF, c['bass'], f32(c['gain']), 0)
        self.dump(-1)
        self.call_m(SERVICE, c['play'] & 0xFFFFFFFF)
        self.dump(-1)
        self.calls.append(f'N:{self.next_rand()}')
        return self.calls


def stop_cases():
    cases = []
    n = 0
    for mode in range(8):
        for active in (5, 0, 13, -1):
            for pause, during in ((0, 0), (1, 0), (1, 1), (0, 1)):
                for car in (0, 1):
                    n += 1
                    if active == -1 and mode <= 2:
                        continue  # the executable writes the tracking of station -1 into the active settings
                    cases.append({'seed': (n * 22695477 + 1) & 0x7FFFFFFF, 'station': 5, 'time': 40000 + 211 * n,
                                  'hours': n % 24, 'days': 1 + n % 28, 'month': 1 + n % 12, 'area': 0,
                                  'riots': False, 'forecast': 0, 'pending': 3, 'special': 0, 'mode': mode,
                                  'init': n % 2, 'listed': (0, 2, -1, 0)[n % 4], 'down': (0, 0, 1, 3)[(n // 4) % 4],
                                  'script': (-1, 4)[(n // 3) % 2], 'menu': (-1, 8)[(n // 5) % 2],
                                  'started': 1234 * (n % 3), 'display': (n // 2) % 2, 'just': (n // 7) % 2,
                                  'enabled': (n // 11) % 2, 'active': active, 'pause': pause, 'during': during,
                                  'car': car})
    return cases


def car_cases():
    cases = []
    n = 0
    for vtype in (0, 1, 2, 3):
        for saved in (-1, 0, 4, 7, 13, 12):
            # (ms since leaving, game hours since, day shift: 0 same day, 1 next day, -1 the last day of
            # the month before)
            for dt, dh, dd in ((1000, 0, 0), (60000, 5, 0), (60001, 0, 0), (30000, 6, 0), (500, 2, -1),
                               (500, 23, -1), (500, 0, 1)):
                for auto in (1, 0):
                    n += 1
                    month = 1 + n % 12
                    time = 200000 + 977 * n
                    hours = (3 + n) % 24
                    days = 1 if dd == -1 else 2 + (n * 7) % 27
                    saved_days = 30 if dd == -1 else days - dd
                    saved_hours = -1 if n % 13 == 0 else (hours - dh) % 24
                    cases.append({'seed': (n * 1664525 + 1013904223) & 0x7FFFFFFF, 'station': (4, 7, 13, 0)[n % 4],
                                  'vehicle_type': vtype, 'time': time, 'hours': hours, 'days': days,
                                  'month': month, 'area': 0, 'riots': False, 'forecast': 0, 'pending': 3,
                                  'special': 0, 'bass': n % 3, 'factor': (0.0, 1.5, -2.25)[n % 3], 'auto': auto,
                                  'saved': saved, 'saved_time': time - dt, 'saved_days': saved_days,
                                  'saved_hours': saved_hours})
    return cases


def talk_cases():
    cases = []
    n = 0
    story = (302, 303, 323, 304, 305, 306, 307, 308, 309)
    for progress in range(len(story) + 1):
        for cities in (0, 1, 2, 3, 4):
            for extra in range(4):
                n += 1
                stats = {s: 1 for s in story[:progress]}
                stats[181] = cities
                # A mix of the other stats the shows depend on.
                x = (n * 2654435761) & 0xFFFFFFFF
                for i, stat in enumerate(range(310, 327)):
                    if extra and (x >> i) & 1:
                        stats[stat] = 1 + (x >> (i + 3)) % 3
                cases.append({'seed': (n * 69069 + 1) & 0x7FFFFFFF, 'station': 11, 'time': 300000 + n,
                              'hours': 12, 'days': 5, 'month': 6, 'area': 0, 'riots': False, 'forecast': 0,
                              'pending': 3, 'special': 0, 'stats': stats, 'picks': 8})
    return cases


def begin_cases():
    cases = []
    n = 0
    for station in (13, 3, 11, 0):
        for vtype in (0, 1, 2, 3, None):
            for enhance in (1, 0):
                for bass in (0, 1, 2):
                    n += 1
                    cases.append({'seed': (n * 134775813 + 1) & 0x7FFFFFFF, 'station': station, 'vehicle_type': vtype,
                                  'time': 500000 + 313 * n, 'hours': n % 24, 'days': 1 + n % 28, 'month': 1 + n % 12,
                                  'area': 0, 'riots': False, 'forecast': n % 512, 'pending': 3, 'special': 0,
                                  'enhance': enhance, 'bass': bass, 'gain': (0.0, 1.5, -2.25)[n % 3],
                                  'play': (0, -3, 4000)[n % 3]})
    return cases


def duck_cases():
    """Volumes as bit patterns: equal, the user's 28/64 effects, music below effects, tiny and zero ones."""
    volumes = ((f32(1.0), f32(1.0)), (f32(28 / 64), f32(1.0)), (f32(1.0), f32(28 / 64)), (f32(0.5), f32(0.015625)),
               (f32(0.015625), f32(1.0)), (0, f32(1.0)), (f32(1.0), 0), (f32(40 / 64), f32(33 / 64)))
    near = tuple(f32(v) for v in (3.0, -4.0, 1.5))
    at15 = tuple(f32(v) for v in (0.0, 15.0, 0.0))
    over15 = tuple(f32(v) for v in (8.660254, 8.660254, 8.660255))
    under15 = tuple(f32(v) for v in (8.660254, 8.660254, 8.660253))
    far = tuple(f32(v) for v in (-30.0, 2.0, 0.25))
    scripts = (
        [[(20014, None), None]] + [[None, None]] * 4,
        [[None, (20040, near)], [None, (20040, at15)], [None, (20040, over15)], [None, (20040, under15)],
         [None, None], [None, None]],
        [[(20014, far), (20041, None)], [(-1, None), None], [(0xFFFF, None), None], [(0xFFFF, near), (5, far)],
         [None, None]],
        [[None, None]] * 3,
        [[(20014, None), None]] * 2 + [[None, None]] * 60,
    )
    cases = []
    n = 0
    for effects, music in volumes:
        for frames in scripts:
            for force in (0, 1):
                n += 1
                cases.append({'effects': effects, 'music': music, 'force': force, 'pause': 0, 'enabled_in_pause': 0,
                              'widescreen': 0, 'time_scale': f32(1.0), 'bass_enhance': n % 2, 'bass': n % 3,
                              'ducked': (0, f32(-3.0), f32(-12.5))[n % 3], 'rate': (0, f32(0.06), f32(0.25))[n % 3],
                              'frames': frames})
    blockers = ({'pause': 1, 'enabled_in_pause': 1}, {'pause': 1, 'enabled_in_pause': 0}, {'widescreen': 1},
                {'time_scale': f32(0.5)}, {'widescreen': 1, 'pause': 1})
    for blocker in blockers:
        for bass in (0, 1, 2):
            c = {'effects': f32(1.0), 'music': f32(1.0), 'force': 1, 'pause': 0, 'enabled_in_pause': 0, 'widescreen': 0,
                 'time_scale': f32(1.0), 'bass_enhance': 1, 'bass': bass, 'ducked': f32(-6.0), 'rate': f32(0.5),
                 'frames': scripts[0]}
            c.update(blocker)
            cases.append(c)
    return cases


def duck_frames(frames):
    def slot(value):
        if value is None:
            return '-'
        event, relative = value
        return f'{event}' + ('' if relative is None else '@' + '/'.join(hexf(v) for v in relative))
    return ';'.join(','.join(slot(v) for v in frame) for frame in frames)


def seq_cases():
    cases = []
    n = 0
    for station in range(0, 12):
        for variant in range(10):
            n += 1
            seed = (n * 2654435761) & 0x7FFFFFFF
            cases.append({
                'seed': seed, 'station': station, 'time': 50000 + 7919 * n,
                'hours': (n * 5) % 24, 'days': 1 + n % 28, 'month': 1 + n % 12, 'area': 1 if variant == 7 else 0,
                'riots': variant in (3, 8), 'forecast': (n * 37) % 512, 'pending': (3, 0, 1, 2)[variant % 4],
                'special': (variant * 3) % 23 if variant % 4 == 3 else variant % 3, 'bass': variant % 3,
                'gain': (0.0, 1.5, -2.25)[variant % 3], 'steps': 12,
                'stop_play': (0, 1234, 40000, 150000, 5000)[variant % 5],
                'stop_length': (200000, 3000, 160000, 60000, 7000)[n % 5],
                'away': (6000, 7001, 20000, 100000, 158000, 170000, 400000)[n % 7],
                'away_hours': (0, 1, 5, 6, 30)[variant % 5], 'skip': variant % 2 == 1})
    # Long runs: the music history fills up (ChooseMusicTrackIndex checks count - 2 entries).
    for station in (1, 3, 5, 8, 9, 10):
        n += 1
        cases.append({'seed': (n * 2246822519) & 0x7FFFFFFF, 'station': station, 'time': 70000 + 13 * n,
                      'hours': 12, 'days': 3, 'month': 4, 'area': 0, 'riots': False, 'forecast': 0, 'pending': 3,
                      'special': 0, 'bass': 0, 'gain': 0.0, 'steps': 200, 'stop_play': 1000,
                      'stop_length': 200000, 'away': 30000, 'away_hours': 0, 'skip': False})
    return cases


def retune_cases():
    cases = []
    presses = [
        [('n', 100), ('', 100), ('', 1600), ('', 2500)],
        [('n', 100), ('n', 300), ('n', 300), ('', 1700), ('', 4100), ('', 100)],
        [('l', 100), ('l', 200), ('', 1501), ('', 2001), ('l', 50), ('', 5000)],
        [('n', 0), ('l', 0), ('', 1600), ('', 4500)],
        [('s3', 100), ('', 100), ('', 2000), ('', 4500), ('s13', 100), ('', 2000), ('s8', 100), ('', 5000)],
        [('n', 2000)] * 15 + [('', 5000)],
        [('l', 2000)] * 15 + [('', 5000)],
        [('', 100), ('n', 1499), ('', 1), ('', 1), ('', 2000)],
        [('n', 3000), ('', 1200), ('', 200), ('', 200), ('', 2500), ('', 1000)],
        [('l', 2100), ('', 1300), ('', 500), ('', 1000), ('', 1000), ('', 2000)],
        [('s12', 100), ('', 2000), ('', 4500), ('s1', 100), ('', 2000), ('s12', 3000), ('', 5000)],
    ]
    n = 0
    for station in (1, 6, 8, 11, 12, 13, 0, 2):
        for vtype in (0, 1, 2, 3, None):
            for camera in (0.0, 0.9, 0.95, 1.5):
                for frames in presses:
                    n += 1
                    if n % 3 and vtype not in (0, None):
                        continue
                    seed = (n * 40503 + 17) & 0x7FFFFFFF
                    cases.append(({'seed': seed, 'station': station, 'time': 90000 + 31 * n, 'hours': n % 24,
                                   'days': 1 + n % 30, 'month': 1 + n % 12, 'area': 0, 'riots': False,
                                   'forecast': n % 512, 'pending': 3, 'special': 0, 'camera': camera,
                                   'vehicle_type': vtype}, frames))
    return cases


def wait_cases():
    cases = []
    n = 0
    for station in range(1, 12):
        for code in (-8, -7, -6, -1):
            for playing in ('next', 'head', 'head1', 'none', 'other'):
                n += 1
                cases.append({'seed': (n * 69069 + 5) & 0x7FFFFFFF, 'station': station, 'time': 120000 + 97 * n,
                              'hours': n % 24, 'days': 1 + n % 30, 'month': 1 + n % 12, 'area': 0, 'riots': False,
                              'forecast': (n * 11) % 512, 'pending': 3, 'special': 0, 'code': code,
                              'playing': playing})
    return cases


def stats_cases():
    cases = []
    n = 0
    # The statics: timeout, hours, days, then 23 seen values (0xB62C5B..0xB62C71), banter index, pending.
    fresh = [-1, -1, -1] + [0] * 23 + [-1, 3]
    for start in range(len(MISSION_STATS_READ)):
        for variant in range(6):
            n += 1
            statics = list(fresh)
            frames = []
            hours, days, month = (n * 7) % 24, 1 + (n * 3) % 31, 1 + n % 12
            stat = MISSION_STATS_READ[start]
            value = (1, 2, 3, 0, 1, 255)[variant]
            frames.append((hours, days, month, {}))
            frames.append((hours, days, month, {stat: value}))
            # Time runs on: within and past the timeout, across a month.
            for step, dh in enumerate((5, 18, 1, 23, 24, 100, 47)):
                total = hours + dh
                hours = total % 24
                days = days + total // 24
                if days > 28 + variant:
                    days = 1 + days % 3
                    month = month % 12 + 1
                extra = {}
                if step == 2 and variant in (1, 4):
                    extra = {MISSION_STATS_READ[(start + 5) % len(MISSION_STATS_READ)]: 1}
                if step == 4 and variant == 2:
                    extra = {181: 2}
                frames.append((hours, days, month, extra))
            cases.append({'statics': [v & 0xFF for v in statics], 'frames': frames})
    # Armed states left by a save: odd clocks, negative values, wraps through month 0 and 13.
    for k in range(40):
        n += 1
        statics = [(k * 37) % 256, (k * 11) % 24 - (k % 3 == 0), (k * 5) % 32 - (k % 4 == 0)] + \
                  [((k + i) % 5) - 2 for i in range(23)] + [k % 22, (0, 1, 2, 3)[k % 4]]
        # Month 0 wraps to December; 13 would read past CClock::daysInMonth, so it is left out.
        frames = [((k * 3) % 24, (k * 7) % 32, (k % 13), {}),
                  ((k * 5) % 24, (k * 2) % 32, (k + 1) % 13, {MISSION_STATS_READ[k % 23]: (k % 4) - 1}),
                  (k % 24, 1 + k % 30, 1 + k % 12, {181: k % 4})]
        cases.append({'statics': [v & 0xFF for v in statics], 'frames': frames})
    return cases


def user_cases():
    cases = []
    n = 0
    for count in (0, 1, 2, 3, 7, 40, 65535):
        for mode in (0, 1, 2, 3, -1):
            for index in (0, -1, -5, 1, 6, 39, 70000):
                n += 1
                cases.append({'seed': (n * 1103515245 + 12345) & 0x7FFFFFFF, 'count': count, 'mode': mode,
                              'index': index, 'picks': 6})
    return cases


def ucat_cases():
    cases = []
    n = 0
    mode_runs = ([0] * 10, [1] * 10, [2] * 10, [0, 0, 2, 2, 1, 1, 2, 0, 0, 0], [2, 1, 2, 1, 0, 2, 0, 1, 1, 2],
                 [1, 2, 2, 2, 2, 0, 0, 0, 0, 0])
    for count in (1, 2, 5, 30):
        for modes in mode_runs:
            for advance in (True, False):
                n += 1
                cases.append({'seed': (n * 2654435761) & 0x7FFFFFFF, 'station': 12, 'time': 60000 + 7919 * n,
                              'hours': n % 24, 'days': 1 + n % 28, 'month': 1 + n % 12, 'area': 0, 'riots': False,
                              'forecast': 0, 'pending': 3, 'special': 0, 'count': count, 'mode': modes[0],
                              'index': n % (count + 1), 'modes': modes, 'advance': advance,
                              'stop_play': (0, 40000, 150000, 158000)[n % 4],
                              'away': (6000, 20000, 157000, 400000)[n % 4]})
    # Left near the end of the track: TrackRadioStation's first 7 s after the saved queue.
    for count in (2, 9):
        for stop_play, away in ((196000, 6000), (199000, 7000), (193000, 9000), (198500, 11000)):
            n += 1
            cases.append({'seed': (n * 2654435761) & 0x7FFFFFFF, 'station': 12, 'time': 60000 + 7919 * n,
                          'hours': n % 24, 'days': 1 + n % 28, 'month': 1 + n % 12, 'area': 0, 'riots': False,
                          'forecast': 0, 'pending': 3, 'special': 0, 'count': count, 'mode': n % 3,
                          'index': 0, 'modes': [n % 3] * 3, 'advance': False, 'stop_play': stop_play,
                          'away': away})
    return cases


def name_cases():
    cases = []
    screens = ((640, 448), (1280, 720), (1920, 1080), (801, 601), (3840, 2160))
    n = 0
    for requested in (1, 8, 12, 13, 0, -1):
        for listed, down in ((0, 0), (1, 0), (-1, 0), (0, 2), (5, 4), (-13, 0), (13, 1), (-20, 0)):
            for display in (0, 1):
                for vtype in (0, 1, 3, None):
                    n += 1
                    width, height = screens[n % len(screens)]
                    time = (1000, 0xFFFFF000, 77777)[n % 3]
                    cases.append({'requested': requested, 'listed': listed, 'down': down, 'display': display,
                                  'vehicle_type': vtype, 'in_vehicle': True, 'user_pause': 0, 'code_pause': 0,
                                  'widescreen': 0, 'replay': 0, 'width': width, 'height': height, 'time': time,
                                  'display_time': (0, time + 1, time + 2500, time - 1)[n % 4] & 0xFFFFFFFF})
    for blocker in ('user_pause', 'code_pause', 'widescreen', 'replay', 'in_vehicle'):
        for value in (0, 1, 2):
            c = {'requested': 8, 'listed': 0, 'down': 0, 'display': 1, 'vehicle_type': 0, 'in_vehicle': True,
                 'user_pause': 0, 'code_pause': 0, 'widescreen': 0, 'replay': 0, 'width': 1280, 'height': 720,
                 'time': 5000, 'display_time': 0}
            c[blocker] = (not value) if blocker == 'in_vehicle' else value
            cases.append(c)
    return cases


NAME_FIELDS = ('requested', 'listed', 'down', 'display', 'vehicle_type', 'in_vehicle', 'user_pause', 'code_pause',
               'widescreen', 'replay', 'width', 'height', 'time', 'display_time')
SEQ_FIELDS = ('seed', 'station', 'time', 'hours', 'days', 'month', 'area', 'riots', 'forecast', 'pending', 'special',
              'bass', 'gain', 'steps', 'stop_play', 'stop_length', 'away', 'away_hours', 'skip')
WAIT_FIELDS = ('seed', 'station', 'time', 'hours', 'days', 'month', 'forecast', 'code', 'playing')
RETUNE_FIELDS = ('seed', 'station', 'time', 'hours', 'days', 'month', 'forecast', 'camera', 'vehicle_type')
USER_FIELDS = ('seed', 'count', 'mode', 'index', 'picks')
DUCK_FIELDS = ('effects', 'music', 'force', 'pause', 'enabled_in_pause', 'widescreen', 'time_scale', 'bass_enhance',
               'bass', 'ducked', 'rate')
STOP_FIELDS = ('seed', 'time', 'hours', 'days', 'month', 'mode', 'init', 'listed', 'down', 'script', 'menu', 'started',
               'display', 'just', 'enabled', 'active', 'pause', 'during', 'car')
CAR_FIELDS = ('seed', 'station', 'vehicle_type', 'time', 'hours', 'days', 'month', 'bass', 'factor', 'auto', 'saved',
              'saved_time', 'saved_days', 'saved_hours')
BEGIN_FIELDS = ('seed', 'station', 'vehicle_type', 'time', 'hours', 'days', 'month', 'forecast', 'enhance', 'bass',
                'gain', 'play')
UCAT_FIELDS = ('seed', 'time', 'hours', 'days', 'month', 'count', 'mode', 'index', 'advance', 'stop_play', 'away')


def field(value):
    if value is None:
        return '-'
    if isinstance(value, bool):
        return str(int(value))
    if isinstance(value, float):
        return hexf(f32(value))
    return str(value)


def prepare(args):
    oracle = RadioOracle(args.exe)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    counts = {}
    lines = []

    def emit(kind, fields):
        lines.append(' '.join([kind] + list(map(str, fields))))
        counts[kind] = counts.get(kind, 0) + 1

    for station in range(-2, 16):
        emit('key', oracle.key(station))
    for c in seq_cases():
        inputs = [field(c[k]) for k in SEQ_FIELDS]
        emit('seq', inputs + ['|'] + oracle.seq(dict(c)))
    for c, frames in retune_cases():
        inputs = [field(c[k]) for k in RETUNE_FIELDS] + [';'.join(f'{p or "-"}:{dt}' for p, dt in frames)]
        emit('retune', inputs + ['|'] + oracle.retune(dict(c), frames))
    for c in wait_cases():
        emit('wait', [field(c[k]) for k in WAIT_FIELDS] + ['|'] + oracle.wait(dict(c)))
    for c in name_cases():
        emit('name', [field(c[k]) for k in NAME_FIELDS] + ['|'] + oracle.name(c))
    for c in stats_cases():
        statics = ','.join(map(str, c['statics']))
        frames = ';'.join(f'{h},{d},{m}' + ''.join(f',{k}={v}' for k, v in vals.items())
                          for h, d, m, vals in c['frames'])
        emit('stats', [statics, frames, '|'] + oracle.stats(c))
    for c in user_cases():
        emit('user', [field(c[k]) for k in USER_FIELDS] + ['|'] + oracle.user(c))
    for c in ucat_cases():
        emit('ucat', [field(c[k]) for k in UCAT_FIELDS] + [','.join(map(str, c['modes']))] + ['|'] +
             oracle.ucat(dict(c)))
    for c, frames in retune_cases():
        if c['station'] != 12 or c['vehicle_type'] not in (0, None):
            continue
        c = dict(c, count=3)
        inputs = [field(c[k]) for k in RETUNE_FIELDS] + [';'.join(f'{p or "-"}:{dt}' for p, dt in frames)]
        emit('uretune', inputs + ['|'] + oracle.retune(c, frames))
    for c in duck_cases():
        inputs = [hexf(c[k]) if k in ('effects', 'music', 'time_scale', 'ducked', 'rate') else str(c[k])
                  for k in DUCK_FIELDS]
        emit('duck', inputs + [duck_frames(c['frames']), '|'] + oracle.duck(c))
    for c in stop_cases():
        emit('stop', [field(c[k]) for k in STOP_FIELDS] + ['|'] + oracle.stop(dict(c)))
    for c in car_cases():
        emit('car', [field(c[k]) for k in CAR_FIELDS] + ['|'] + oracle.car(dict(c)))
    for c in talk_cases():
        stats = ','.join(f'{k}={v}' for k, v in sorted(c['stats'].items()))
        emit('talk', [field(c['seed']), stats, str(c['picks']), '|'] + oracle.talk(dict(c)))
    for c in begin_cases():
        emit('begin', [field(c[k]) for k in BEGIN_FIELDS] + ['|'] + oracle.begin_service(dict(c)))
    args.output.write_text('\n'.join(lines) + '\n', encoding='utf-8', newline='\n')
    identity = {'executable_sha256': EXE_HASH, 'unicorn_version': UNICORN_VERSION, **counts,
                'fixture_sha256': hashlib.sha256(args.output.read_bytes()).hexdigest(),
                'method': 'Unicorn x86, x87 PC=24; the original CAERadioTrackManager functions on the manager at '
                          '0x8CB6F8 and its history arrays; CRT rand from the seed; hardware, frontend, weather, pad, '
                          'vehicle and font calls recorded'}
    args.output.with_suffix('.identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf-8')
    print(', '.join(f'{count} {name}' for name, count in counts.items()))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('exe', type=Path)
    parser.add_argument('output', type=Path)
    prepare(parser.parse_args())
