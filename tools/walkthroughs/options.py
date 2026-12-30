"""Validate native option commits and executable, illustrated postconditions."""


def observed_input(report, index):
    if type(index) is not int or not 0 <= index < len(report['inputs']):
        raise ValueError('Option coverage lacks observed input evidence')
    edge = report['inputs'][index]
    if edge.get('pressed') is not True or edge.get('fixture') is not False:
        raise ValueError('Option coverage lacks non-fixture observed input evidence')


def checked_options(report, required, singletons=()):
    """A check must refer to a commit in this run, and verified result steps."""
    commits = report.get('option_commits', [])
    fixtures = report.get('fixtures', [])
    for commit in commits:
        observed_input(report, commit['input_index'])
        index = commit['option']
        if type(index) is not int or (commit['item'], index) not in required:
            raise ValueError('Unknown observed option')
        if type(commit['instructions']) is not int or commit['instructions'] < 0:
            raise ValueError('Invalid option commit instruction evidence')
        if type(commit['fixture_count']) is not int or not 0 <= commit['fixture_count'] <= len(fixtures):
            raise ValueError('Invalid option fixture evidence')
    covered = set()
    for check in report.get('option_checks', []):
        index = check['commit_index']
        if type(index) is not int or not 0 <= index < len(commits):
            raise ValueError('Option check lacks a native commit')
        commit = commits[index]
        fixture_end = check['fixture_count']
        if (type(fixture_end) is not int or not commit['fixture_count'] <= fixture_end <= len(fixtures)
                or any('passed' in fixture for fixture in fixtures[commit['fixture_count']:fixture_end])):
            raise ValueError('Option postconditions used setup interventions')
        start, end = check['step_start'], check['step_end']
        if (type(start) is not int or type(end) is not int
                or not 0 <= start < end <= len(report['steps'])):
            raise ValueError('Option check lacks illustrated postconditions')
        if (type(check['instructions_start']) is not int or type(check['instructions_end']) is not int
                or not commit['instructions'] <= check['instructions_start'] <= check['instructions_end']):
            raise ValueError('Option check precedes its native commit')
        # A different selection invalidates the earlier option's result check.
        if any(other['item'] == commit['item'] and other is not commit
               and commit['instructions'] <= other['instructions'] <= check['instructions_end']
               for other in commits[index+1:]):
            raise ValueError('Option changed before its postconditions completed')
        covered.add((commit['item'], commit['option']))
    for check in report.get('option_singletons', []):
        item, option = check['item'], check['option']
        if item not in singletons or type(option) is not int or option != 0 or (item, option) not in required:
            raise ValueError('Unknown unchanged singleton option')
        observed_input(report, check['input_index'])
        if report['inputs'][check['input_index']].get('name') != 'menu_ok_button':
            raise ValueError('Singleton confirmation requires a native OK input')
        if any(commit['item'] == item for commit in commits):
            raise ValueError('Singleton confirmation has a native commit')
        start, end = check['step_start'], check['step_end']
        if (type(start) is not int or type(end) is not int
                or not 0 <= start < end <= len(report['steps'])):
            raise ValueError('Singleton confirmation lacks illustrated postconditions')
        if (type(check['instructions_start']) is not int or type(check['instructions_end']) is not int
                or not 0 <= check['instructions_start'] <= check['instructions_end']):
            raise ValueError('Invalid singleton confirmation instructions')
        count = check['fixture_count']
        if type(count) is not int or not 0 <= count <= len(fixtures):
            raise ValueError('Invalid singleton confirmation fixtures')
        covered.add((item, option))
    return covered
