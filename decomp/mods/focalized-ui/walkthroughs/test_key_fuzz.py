"""The fuzz's seeds name the same key sequences on every run."""
from . import key_fuzz


def test_a_seed_names_one_bounded_sequence():
    first = key_fuzz.sequence(3, start='menu')
    assert first == key_fuzz.sequence(3, start='menu')
    assert first[0] == 'menu' and len(first) == key_fuzz.LENGTH + 1
    assert set(first[1:]) <= {key for key, _ in key_fuzz.ALPHABET}
    assert first != key_fuzz.sequence(4, start='menu')


def test_every_seed_is_its_own_guide():
    for start, seeds in key_fuzz.SEEDS.items():
        for seed in seeds:
            assert getattr(key_fuzz, f'{start}_seed_{seed}').walkthrough_factory


def test_a_sweep_names_inclusive_seed_ranges():
    assert key_fuzz._seed_ranges('menu=0-47,q=100-131') == {
        'menu': range(0, 48), 'q': range(100, 132)}
    assert key_fuzz._seed_ranges('') == {}
