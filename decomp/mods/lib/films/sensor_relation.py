"""The relation between two bodies' sensors: s_body = S @ s_source on white-balanced raw RGB, rows summing to 1.

sensor-relations.generated.json holds one S per pair of sensors, fitted by sensor_relation.py on the ColorChecker
patches of raw files of one test chart. A pair without a common chart goes through a pair of bodies shot on both.
"""
import json
from pathlib import Path

import numpy as np

RELATIONS = Path(__file__).parent/'sensor-relations.generated.json'


def sensor_id(firmware_id):
    """The body's sensor (registry generation.sensor_id)."""
    from tools import firmware_registry
    sensor = firmware_registry.load(firmware_id)['generation'].get('sensor_id')
    if not sensor:
        raise ValueError(f'{firmware_id}: no generation.sensor_id in its firmware.json')
    return sensor


def sensor_relation(source, body):
    """S for the sensors of firmware ids `source` and `body`."""
    key = f'{sensor_id(source)} -> {sensor_id(body)}'
    relations = json.loads(RELATIONS.read_text())['relations']
    if key not in relations:
        raise ValueError(f'no {source}-to-{body} sensor relation ({key})')
    return np.array(relations[key])
