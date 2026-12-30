"""Balance reusable checkpoint batches from recorded case wall times."""
from concurrent.futures import ThreadPoolExecutor


def build_fixtures(fixtures,build_one):
    """Two independent static builds at once; preparation guards descendants."""
    with ThreadPoolExecutor(max_workers=2) as executor:
        futures={fixture:executor.submit(build_one,fixture) for fixture in fixtures}
        return {fixture:future.result() for fixture,future in futures.items()}


def case_seconds(theme,mod,name,means):
    key=f"{theme}/{'mod' if mod else 'stock'}/{name}"
    if key in means:return means[key]['mean_seconds']
    if name=='dynamic':return 225
    return 40 if name=='random' else 20


def shooting_batches(theme,cases,means):
    """Two balanced batches; each restores one checkpoint between its cases."""
    if len(cases)<3:return [cases]
    buckets=[[],[]];costs=[0,0]
    for case in sorted(cases,key=lambda item:-case_seconds(theme,*item,means)):
        index=min(range(2),key=costs.__getitem__)
        buckets[index].append(case);costs[index]+=case_seconds(theme,*case,means)
    return [bucket for bucket in buckets if bucket]


def task_seconds(theme,options):
    return 5+sum(case_seconds(theme,*case,getattr(options,'case_means',{})) for case in options.task_cases)


def task_priority(task):
    """Stock card preflight first; then longest ready batch across all themes."""
    theme,options=task[:2];mod=options.task_cases[0][0]
    return (int(mod),int(options.prefix_kind!='card') if not mod else 0,
            -task_seconds(theme,options),theme,options.task_id)
