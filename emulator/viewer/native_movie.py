"""Stock movie recording through a body's native movie-record control.

Shared by the EXR II walkthrough adapters (X70Camera, NativeMenuCamera): each
supplies `movie_record_input`, `start_movie_recording` and
`_record_key_contact('movie_record_button')` for its own input system. The
workflow observes the native H.264 codec and the drained SD card only.
"""
from emulator.testbed.timing import TICKS_PER_SECOND


class NativeMovieWorkflow:
    # The board profile the stock runner selects for a guide declaring `stock_movie`.
    MOVIE_RECORDING_PROFILE = {'inputs': 'movie-recording'}

    def take_movie(self, seconds=1):
        """Press the movie-record control, record `seconds` of guest time, press
        it again, then return the one new complete MOV on the drained SD card."""
        from emulator.viewer.xp5.walkthrough import movie_summary
        from tools.walkthroughs.movies import avc_state, card_movie_paths, press_movie_button, saved_movie
        if not seconds > 0:
            raise ValueError('A movie requires a positive duration')
        existing = card_movie_paths(self)
        start = avc_state(self)
        press_movie_button(self, self.guide, lambda: avc_state(self)['frames'] > start['frames'],
                           'native movie encoding starts', 15, capture=False, start=True)
        started = self.board.virtual_ticks
        target = started + round(seconds * TICKS_PER_SECOND)
        self.wait_until(lambda: self.board.virtual_ticks >= target, f'{seconds:g} s of movie recording',
                        seconds=seconds + 1, until_tick=target)
        encoded = avc_state(self)['frames'] - start['frames']
        written = saved_movie(self, existing, encoded)
        press_movie_button(self, self.guide, written, 'recorded movie saved to the SD card', 45,
                           capture=True, start=False)
        saved = written.saved
        movie = movie_summary(saved['raw'])
        movies = self.guide.report.setdefault('movies', [])
        artifact = f'movie-{len(movies)}.mov'
        (self.output/artifact).write_bytes(saved['raw'])
        movie.update(path=saved['path'], artifact=artifact, dimensions=(movie['width'], movie['height']),
                     encoded_frames=encoded)
        movies.append(dict(movie, instructions=self.board.instructions, virtual_ticks=self.board.virtual_ticks))
        return movie

    def observe_recorded_movie(self, movie):
        """Decode every video frame of the guest-written SD card file on the host."""
        from emulator.viewer.xp5.walkthrough import decode_movie
        shown = decode_movie(self.card_file(movie['path']))
        self.guide.report.setdefault('movie_decodes', []).append(dict(shown, path=movie['path']))
        return shown
