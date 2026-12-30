"""Movie checks of the X-Processor Pro stock walkthroughs: record a movie, then play, pause and stop it.

The top-plate movie button starts and stops a recording; in PLAY the selector's DOWN plays and pauses a movie and UP
stops it. A recording is the file the firmware wrote to the SD card. Playing is read from the devices the firmware
drives: the movie codec's count of finished pictures and its stream, which must hold pictures of that file, and the
frames the LCD publishes. Nothing here writes guest memory.
"""
import json

CODEC = 'xpp-movie-codec'
CONVERTER = 'xpp-image-converter'
MOVIE_BUTTON = 'movie_record_button'
STREAM_WINDOWS = ((0x490, 0x494), (0x498, 0x49C))
START_CODE = b'\0\0\0\1'
# Bytes read from a stream window, and of a picture in it, to find that picture in the movie file.
WINDOW_BYTES, PICTURE_BYTES = 256 * 1024, 64
# Guest time a paused or stopped movie must decode nothing: at least 12 pictures at 24 frames a second.
HOLD_SECONDS = 0.5
# An idle second runs some 5M instructions: this step is a few pictures of a playing movie.
STEP_INSTRUCTIONS = 250_000


def window_pictures(stream):
    """The first bytes of every whole coded picture (H.264 slice) in an Annex B stream window."""
    units = stream.split(START_CODE)[1:-1]
    return [unit[:PICTURE_BYTES] for unit in units if len(unit) >= PICTURE_BYTES and unit[0] & 0x1F in (1, 5)]


class Movie:
    """Mixin of `XppCamera`: the movie checks of the stock `record-movie` and `playback-movie` guides."""

    def _movie_device(self, kind):
        states = json.loads(self.board.native.device_states(kind))
        if len(states) != 1:
            raise RuntimeError(f'Expected one {kind}, found {len(states)}')
        return states[0]

    def _coded_pictures(self):
        return self._movie_device(CODEC)['pictures']

    def _movies(self):
        """Movie files in the camera folders of the SD card: path -> bytes."""
        from tools.emulator.prepare.card import CardFiles
        found = {}

        def walk(entries):
            for entry in entries:
                if entry['kind'] == 'directory':
                    walk(entry.get('children') or ())
                elif entry['path'].upper().startswith('/DCIM/') and entry['path'].upper().endswith('.MOV'):
                    found[entry['path']] = entry['bytes']
        tree = CardFiles.for_board(self.board).tree()
        walk(tree['entries'] if isinstance(tree, dict) else tree)
        return found

    def _hold(self, seconds):
        end = self.board.virtual_ticks + round(seconds * self.ticks_per_second)
        while self.board.virtual_ticks < end:
            self._run(STEP_INSTRUCTIONS)

    def _press_movie_button(self):
        self.set_input(MOVIE_BUTTON, 'pressed', edge=True)
        self.set_input(MOVIE_BUTTON, 'released', edge=False)

    def _report_movie(self, name, **facts):
        facts.update(instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks)
        if self.guide is not None:
            self.guide.report.setdefault(name, []).append(facts)
        return facts

    def take_movie(self, seconds=1):
        """Start a movie, keep it running for `seconds` after its first coded picture, and stop it: the one new,
        complete movie file on the SD card, once REC is back."""
        from emulator.viewer.xp5.walkthrough import movie_summary
        from tools.emulator.prepare.card import CardBusy, CardChanged, CardUnavailable, InvalidFile
        if not seconds > 0:
            raise ValueError('A movie requires a positive duration')
        if self.mode() != self.catalog.modes['record']:
            raise RuntimeError('A movie starts from REC')
        incomplete = CardBusy, CardChanged, CardUnavailable, InvalidFile
        before = {}

        def inventory():
            try:
                before.update(self._movies())
            except incomplete:
                return False
            return True
        self.wait_until(inventory, 'a complete SD card inventory', seconds=15)
        coded = self._coded_pictures()
        self._press_movie_button()
        self.wait_until(lambda: self._coded_pictures() > coded, 'the first coded picture', seconds=5)
        self._hold(seconds)
        self._press_movie_button()
        movie = {}

        def saved():
            try:
                fresh = sorted(path for path in self._movies() if path not in before)
                if len(fresh) > 1:
                    raise RuntimeError(f'One recording saved more than one movie: {fresh}')
                if not fresh:
                    return False
                movie.update(movie_summary(self.card_file(fresh[0])), path=fresh[0])
            except (*incomplete, ValueError):
                return False
            return True
        self.wait_until(saved, 'a new complete movie on the SD card', seconds=20)
        markers = len(self.markers())
        marker = self.catalog.data['observation']['live_view_marker']

        def live_view():
            log = self.markers()
            return self.mode() == self.catalog.modes['record'] and marker in log[markers if len(log) >= markers else 0:]
        self.wait_until(live_view, 'REC live view after the movie', seconds=15)
        self._settle_lcd(quiet=20_000_000)
        return self._report_movie('movies', **movie, coded_pictures=self._coded_pictures() - coded)

    def observe_recorded_movie(self, movie):
        """Decode every picture of the movie file on the host."""
        from emulator.viewer.xp5.walkthrough import decode_movie
        shown = decode_movie(self.card_file(movie['path']))
        self._report_movie('movie_decodes', **shown, path=movie['path'])
        return shown

    def _stream_pictures(self, payload):
        """How many whole pictures in the codec's stream windows are pictures of the movie file."""
        words = {int(key): value for key, value in self._movie_device(CODEC)['registers'].items()}
        found = 0
        for base, size in STREAM_WINDOWS:
            length = min(words.get(size, 0) & 0xFFFFFFF, WINDOW_BYTES)
            if base in words and length:
                stream = bytes(self.board.read_memory(words[base], length, 0))
                found += sum(picture in payload for picture in window_pictures(stream))
        return found

    def _lcd_picture(self):
        """The newest LCD frame's sequence, and whether most of it is not black."""
        from .walkthrough import LCD
        sequence, width, height, bgra, _ = self._frames[LCD]
        lit = sum(max(bgra[at:at + 3]) > 8 for at in range(0, len(bgra), 4 * 97))
        return sequence, lit * 2 * 97 > width * height

    def _press_movie_key(self, key):
        """Hold a selector key only until the stock scanner accepts it. A guide action would wait for the picture to
        settle, and a hold counted in instructions for an idle camera: both can outlast a short movie."""
        control = self._menu_control(key)
        self.set_input(control, 'pressed', edge=True)
        self.set_input(control, 'released', edge=False)

    def enter_movie_playback(self, movie):
        """PLAY to the newest file, then DOWN plays it: the codec decodes pictures of exactly this file, the
        converter stores them for the display, and the LCD shows a picture. The LCD publishes only frames that
        differ, so a flat scene gives few."""
        paths = self._movies()
        if movie['path'] != max(paths, default=None):
            raise ValueError('The requested movie is not the newest one on the SD card')
        payload = self.card_file(movie['path'])
        standby = self._coded_pictures()
        if self.mode() != self.catalog.modes['play']:
            with self.guide.action():
                self._press_button('playback_button')
        self.wait_until(lambda: self.mode() == self.catalog.modes['play'] and self._coded_pictures() > standby,
                        "PLAY with the movie's first picture", seconds=15)
        stored = self._movie_device(CONVERTER)['jobs']
        self._movie_length = movie['frames']
        same, frames = 0, self._play_movie()

        def from_the_file():
            nonlocal same
            same = same or self._stream_pictures(payload)
            return same > 0 and self._movie_device(CONVERTER)['jobs'] > stored
        self.wait_until(from_the_file, "the codec to play this file's pictures", seconds=5,
                        max_run_instructions=STEP_INSTRUCTIONS)
        return self._report_movie('movie_playback', step='play', path=movie['path'], decoded_frames=self._played(),
                                  displayed_frames=frames, stream_pictures=same)

    def _play_movie(self):
        """DOWN plays the stopped movie from its start, once its standby screen takes keys. The player clears the
        LCD first: the LCD frames with a picture that followed that black one."""
        self._settle_lcd(quiet=20_000_000)
        self._play_start = self._coded_pictures()
        sequences, cleared = set(), False
        self._press_movie_key('down')

        def shown():
            nonlocal cleared
            sequence, picture = self._lcd_picture()
            cleared = cleared or not picture
            if cleared and picture:
                sequences.add(sequence)
            return self._played() > 1 and bool(sequences)
        self.wait_until(shown, 'the movie to play', seconds=5, max_run_instructions=STEP_INSTRUCTIONS)
        return len(sequences)

    def _played(self):
        """Pictures decoded since the movie last started from its beginning."""
        return self._coded_pictures() - self._play_start

    def _idle_codec(self, description):
        """Wait until the codec decodes nothing for `HOLD_SECONDS`; its picture count then."""
        since = [self._coded_pictures(), self.board.virtual_ticks]

        def idle():
            now = self._coded_pictures()
            if now != since[0]:
                since[:] = now, self.board.virtual_ticks
            return self.board.virtual_ticks - since[1] >= HOLD_SECONDS * self.ticks_per_second
        self.wait_until(idle, description, seconds=5)
        if self.mode() != self.catalog.modes['play']:
            raise RuntimeError('The camera left PLAY')
        return since[0]

    def _still_playing(self):
        """Whether the movie has pictures left once the codec has decoded another one. A codec that is already idle
        with pictures left has stalled, and looks just like a paused one."""
        if self._played() >= self._movie_length:
            return False
        before = self._coded_pictures()
        self.wait_until(lambda: self._coded_pictures() > before, 'the movie to be playing before the pause',
                        seconds=HOLD_SECONDS, max_run_instructions=STEP_INSTRUCTIONS)
        return self._played() < self._movie_length

    def pause_movie_playback(self):
        """DOWN pauses the playing movie: the codec decodes pictures up to the key, and then stops with pictures of
        the movie left. A short movie can have ended since it was started, and then plays again first."""
        if not self._still_playing():
            self._play_movie()
            self._still_playing()
        self._press_movie_key('down')
        self._idle_codec('the movie to pause')
        if not self._played() < self._movie_length:
            raise RuntimeError(f'The movie ended instead of pausing: {self._played()} of {self._movie_length} pictures')
        return self._report_movie('movie_playback', step='pause', paused=True, decoded_frames=self._played(),
                                  movie_frames=self._movie_length)

    def stop_movie_playback(self):
        """UP stops the paused movie: the camera stays in PLAY, and DOWN then plays the whole movie, not the rest
        that the pause had left."""
        paused = self._played()
        self._press_movie_key('up')
        self._idle_codec('the movie to stop')
        self._play_movie()
        self._idle_codec('the whole movie to play')
        if self._played() < self._movie_length:
            raise RuntimeError(f'The movie did not start again: {self._played()} of {self._movie_length} pictures')
        return self._report_movie('movie_playback', step='stop', stopped=True, paused_at=paused,
                                  decoded_frames=self._played(), movie_frames=self._movie_length)
