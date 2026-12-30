"""The saved walkthrough report and its location on disk."""
import os
from pathlib import Path
import subprocess


# Saved consumers include release grading, media ingestion, stock qualification,
# the preview and the physical camera key-route rehearsal.
GUIDE_FIELDS = (
    'schema', 'identity', 'title', 'role', 'feature', 'passed', 'stage', 'error',
    'traceback', 'assertion_failure', 'execution_failure', 'mode', 'media',
    'start_from', 'steps', 'poster', 'video',
    'video_clean', 'still', 'hero', 'presentation', 'recording_metrics',
    'inputs', 'interactions', 'prerequisites', 'execution', 'stock_checks',
    'option_commits', 'option_checks', 'option_singletons', 'screen_observations',
    'option_catalogs', 'scenario_checks', 'welcome_boots', 'welcome_closes',
    'reel_edits', 'focalized_menu_media', 'performance', 'default_glass_frame_timing',
    'key_route', 'kept_photos', 'stock_sd',
    'settings_store_watch', 'ibis', 'lifetime', 'makernote_rules', 'residency_error', 'source', 'trial',
    'not_checked',
    # The body's guest instruction budget and what the guide used of it (instruction_budget.py).
    'guest_instruction_budget',
    # A guide's own measurements: guide.report.setdefault('results', {})[name] = value.
    'results',
)


def _fields(record, fields):
    return {key: record[key] for key in fields if key in record}


def _saved_capture(capture):
    record = _fields(capture, ('canvas_identity', 'canvas_screen', 'menu_pointer', 'cursor', 'frame_memory'))
    metadata = capture.get('output_metadata')
    if isinstance(metadata, dict):
        record['output_metadata'] = _fields(metadata, ('source_kind', 'since_frame', 'frame', 'quiet_frames'))
    return record


def saved_guide(report):
    """Persist the result and proof consumed after the walkthrough exits."""
    record = _fields(report, GUIDE_FIELDS)
    if 'fixtures' in report:
        # Option and scenario receipts index this list and distinguish a setup
        # intervention by the presence of `passed`.
        record['fixtures'] = [_fields(row, ('description', 'passed')) for row in report['fixtures']]
    if 'checks' in report:
        record['checks'] = [_fields(row, ('name', 'passed', 'step')) for row in report['checks']]
    if report.get('screen_observations') and 'captures' in report:
        # Preserve the frame indices used by the illustrated-screen checks.
        record['captures'] = [_saved_capture(row) for row in report['captures']]
    return record


def output_allowed(output, root):
    """Whether `output` is an ignored path of this checkout or of the shared
    media store, which every checkout's website recordings write."""
    from .media_store import MediaStore
    output = Path(output).resolve()
    for checkout in (Path(root).resolve(), MediaStore().media.parent.resolve()):
        if output.is_relative_to(checkout):
            return subprocess.run(['git', 'check-ignore', '-q', str(output)],
                                  cwd=checkout).returncode == 0
    return False


def reports(directory):
    result = []
    for parent, directories, names in os.walk(directory):
        directories[:] = [name for name in directories if name not in ('.history', '.inputs')]
        if 'guide.json' in names:
            result.append(Path(parent) / 'guide.json')
    return sorted(result)
