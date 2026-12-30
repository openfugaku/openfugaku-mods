"""Count a shared choice catalog once, with an exercised option in every row.

The compiled declaration supplies sharing; equal labels alone never do.
Index -1 denotes a row's at-least-one requirement in coverage diagnostics.
Observed commits and screenshots retain their real row and nonnegative index.
"""
from collections import Counter


def options(values, choice_sets):
    required = set(values)
    return covered_options(required, required, choice_sets)


def covered_options(values, required, choice_sets):
    required = set(required)
    groups = Counter(choice_sets.get(row, row) for row in {row for row, _ in required})
    result = set()
    # Evidence is validated against the full linked inventory before counting.
    # A release subset must still use one of its own required rows; another
    # component sharing the catalog cannot supply its exercised-row evidence.
    for row, index in set(values) & required:
        owner = choice_sets.get(row, row)
        result.add((owner, index))
        if groups[owner] > 1:
            result.add((row, -1))
    return result


def screens(values, choice_sets, choice_rows):
    """Only shared pickers merge; Q displays and declared screens stay distinct."""
    picker = {(row, index) for surface, row, index in values
              if surface == 'menu' and row in choice_rows}
    ordinary = {key for key in values if key[0] != 'menu' or key[1] not in choice_rows}
    return ordinary | {('menu', row, index) for row, index in options(picker, choice_sets)}


def covered_screens(values, required, choice_sets, choice_rows):
    picker = {(row, index) for surface, row, index in values
              if surface == 'menu' and row in choice_rows}
    required_picker = {(row, index) for surface, row, index in required
                       if surface == 'menu' and row in choice_rows}
    ordinary = {key for key in values if key[0] != 'menu' or key[1] not in choice_rows}
    return ordinary | {('menu', row, index) for row, index in
                       covered_options(picker, required_picker, choice_sets)}
