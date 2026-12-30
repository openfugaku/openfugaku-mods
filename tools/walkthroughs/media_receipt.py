"""Validate the ownership receipt and video bytes of a saved recording."""
from hashlib import file_digest

from .media_contracts import menu_contract


VERSION = 4


def file_hash(path):
    with path.open('rb') as stream:
        return file_digest(stream, 'sha256').hexdigest()


def require_receipt(report, recording=None, *, required=False):
    """Validate before reuse or store writes; old reports are not focal proof."""
    receipt = report.get('focalized_menu_media')
    if not required and receipt is None:
        return
    contract = menu_contract(report.get('identity', {}).get('walkthrough'))
    if (not isinstance(receipt, dict) or receipt.get('schema') != VERSION
            or receipt.get('policy') != contract.policy or receipt.get('allowed_styles') != list(contract.styles)
            or receipt.get('allowed_owners') != list(contract.owners)
            or receipt.get('passed') is not True
            or receipt.get('violations') or receipt.get('samples', 0) < 1
            or receipt.get('emitted_frames', 0) < 1
            or receipt.get('checked_emitted_frames') != receipt.get('emitted_frames')
            or receipt.get('emitted_frames') != report.get('recording_metrics', {}).get('written_frames')):
        raise ValueError('Missing or failing Focalized UI media receipt')
    owners = receipt.get('menu_owners')
    permitted = set(contract.owners)
    if (not isinstance(owners, dict) or set(owners) - permitted
            or any(type(count) is not int or count < 1 for count in owners.values())
            or sum(owners.values()) != receipt.get('menu_samples')):
        raise ValueError('Missing or failing menu renderer ownership counts')
    for field in ('video', 'video_clean'):
        asset = receipt.get('videos', {}).get(field)
        if not isinstance(asset, dict) or asset.get('file') != report.get(field) or not asset.get('sha256'):
            raise ValueError('Focalized UI media receipt does not identify '+field)
        if recording is not None:
            path = recording/asset['file']
            if not path.resolve().is_relative_to(recording.resolve()) or file_hash(path) != asset['sha256']:
                raise ValueError('Focalized UI media bytes differ: '+field)
