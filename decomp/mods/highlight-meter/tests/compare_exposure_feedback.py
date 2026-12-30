#!/usr/bin/env python3
"""Compare native feedback runs, including AF-time sensor/digital-gain changes."""
import argparse
import csv
from hashlib import sha256
import json
import math
from pathlib import Path
import re

import numpy as np
from decomp.mods.highlight_meter.tests.analyze_exposure_feedback import summarize


def digest(path):return sha256(path.read_bytes()).hexdigest()


def validate_identity(before,after):
    identities=[json.loads((d/'feedback.json').read_text())['identity']for d in [*before,*after]]
    for key in ('firmware_sha256','runner_sha256','board_profile_sha256','emulator_extension_sha256'):
        if len({i[key]for i in identities})!=1:raise ValueError('Comparison identity mismatch: '+key)


def validate_design(before,after):
    groups=[[json.loads((d/'feedback.json').read_text())for d in paths]for paths in (before,after)]
    designs=[[(p['phase'],p['seconds'],p['white_luminance'])for run in group for p in run['phases']]for group in groups]
    if designs[0]!=designs[1]:raise ValueError('Comparison phase order or scene steps differ')
    receipts=[run for group in groups for run in group]
    for key in ('focus_mode','pre_af','af_area','preserve_iso'):
        if len({r['configuration'][key]for r in receipts})!=1:raise ValueError('Comparison configuration mismatch: '+key)
    for key in ('seed','peak_x','crest_width','window_base','noise','jitter'):
        if len({json.dumps(r['scene'][key],sort_keys=True)for r in receipts})!=1:raise ValueError('Comparison scene mismatch: '+key)


def load(directories):
    result={}
    for directory in directories:
        receipt=json.loads((directory/'feedback.json').read_text())
        if receipt['failure'] is not None:raise ValueError('Incomplete feedback run: '+str(directory))
        frames=json.loads((directory/'frames.json').read_text())
        for phase in receipt['phases']:
            cells=int(re.match(r'cells-(\d+)-',phase['phase'])[1])
            result.setdefault(cells,[]).append((phase,[r for r in frames if r['phase']==phase['phase']],directory))
    return result


def metrics(phase,frames,previous,target):
    times=np.array([r['seconds']for r in frames])
    values=np.array([math.log2(r['preview_light'])for r in frames])
    sensor=np.array([r['exposure_ev']for r in frames])
    late=times>=phase['seconds']/2
    final=float(np.median(values[late]));tolerance=.05
    outside=np.flatnonzero(np.abs(values-target)>tolerance)
    settled=0. if not len(outside) else (float(times[outside[-1]+1]) if outside[-1]+1<len(times) else None)
    start=values[0] if previous is None else previous['final_preview_ev']
    direction=float(np.sign(target-start))
    overshoot=float(max(0.,np.max(direction*(values-target)))) if abs(target-start)>.25 else None
    result=dict(phase=phase['phase'],frames=len(frames),final_preview_ev=final,final_sensor_ev=float(np.median(sensor[late])),
        target_preview_ev=target,target_error_ev=final-target,
        late_mean_error_ev=float(np.mean(values[late]-target)),
        late_max_abs_error_ev=float(np.max(np.abs(values[late]-target))),
        late_preview_span_ev=float(np.ptp(values[late])),late_sensor_span_ev=float(np.ptp(sensor[late])),
        settling_seconds=settled,tolerance_ev=tolerance,overshoot_ev=overshoot,
        maximum_adc_clip_fraction=max(r['clip_fraction']for r in frames),
        digital_gains=sorted({r['digital_gain_q10']for r in frames}),white_luminance=phase['white_luminance'],
        focus_span_mm=float(np.ptp([r['sensor']['focus_shift_mm']for r in frames])),
        focus_modes=sorted({r['af']['focus_mode']for r in frames}),
        exposure_dispatches=sorted({r['af']['exposure_dispatch']for r in frames}))
    if previous is not None:
        expected=-math.log2(phase['white_luminance']/previous['white_luminance'])
        result.update(preview_change_ev=final-start,expected_scene_change_ev=expected,
            tracking_error_ev=final-start-expected)
    return result


def demand_metrics(captures,start,seconds):
    rows=[]
    for row in captures:
        if row.get('enabled')!=1 or row.get('selected')is None:continue
        state=row.get('damping')or {}
        if not row.get('raw_valid',1) or not state.get('valid',1):continue
        # Archived controller traces retain their independently evaluated raw target.
        raw=state.get('target',row.get('reference_result',row['selected']))
        rows.append(((row['ticks']-start)/12_000_000,raw/100,row['source_offset']/100,row['selected']/100))
    if not rows:return {}
    times,targets,sources,commands=np.array(rows).T
    late=times>=seconds/2
    if not np.any(late):return {}
    reference=float(np.mean(targets[late]))
    def settled(values):
        outside=np.flatnonzero(np.abs(values-reference)>.05)
        return 0. if not len(outside)else(float(times[outside[-1]+1])if outside[-1]+1<len(times)else None)
    return dict(gr_target_mean_ev=reference,
        gr_minus_source_mean_ev=float(np.mean(targets[late]-sources[late])),
        command_minus_gr_mean_ev=float(np.mean(commands[late]-targets[late])),
        native_source_span_ev=float(np.ptp(sources[late])),
        native_source_settling_seconds=settled(sources),command_settling_seconds=settled(commands))


def plot_target_tracking(runs,captures,out):
    import matplotlib.pyplot as plt
    cells=sorted(runs)
    fig,axes=plt.subplots(len(cells),3,figsize=(18,3*len(cells)),squeeze=False,layout='constrained')
    for row,count in enumerate(cells):
        origin=None
        for phase,frames,directory in runs[count]:
            if phase['phase'].endswith('-multi'):continue
            if origin is None:origin=frames[0]['ticks']
            name=phase['phase']
            panel=0 if name.endswith('-highlight')else(1 if '-step-'in name else 2)
            ax=axes[row,panel]
            data=[r for r in captures[directory]if r['phase']==name and r.get('enabled')==1
                and r.get('selected')is not None and r.get('raw_valid',1)
                and (r.get('damping')or {}).get('valid',1)]
            if not data:continue
            times=np.array([(r['ticks']-origin)/12_000_000 for r in data])
            raw=np.array([(r.get('damping')or {}).get('target',r.get('reference_result',r['selected']))/100 for r in data])
            commands=np.array([r['selected']/100 for r in data])
            source=np.array([r['source_offset']/100 for r in data])
            start=frames[0]['ticks']-frames[0]['seconds']*12_000_000
            late=[i for i,r in enumerate(data)if r['ticks']>=start+phase['seconds']/2*12_000_000]
            reference=float(np.mean(raw[late]))
            for values,label,color,width in [(raw,'raw GR','#aaa',.5),(commands,'command','#126fba',1.),(source,'capture reference','#d36b17',1.)]:
                ax.plot(times,values,color=color,linewidth=width,
                    label=label if not any(line.get_label()==label for line in ax.lines)else None)
            ax.fill_between([times[0],times[-1]],reference-.05,reference+.05,color='#222',alpha=.08)
            ax.hlines(reference,times[0],times[-1],color='#222',linestyle=':',linewidth=.7)
        for col,title in enumerate(('HIGHLIGHT selection','Scene radiance steps','AF half-press and release')):
            axes[row,col].set(xlabel='Seconds after HIGHLIGHT selection',ylabel=f'{count} cells: target (EV)',title=title)
            axes[row,col].grid(alpha=.2);axes[row,col].legend(loc='best')
    fig.savefig(out/'target-tracking.png',dpi=160);fig.savefig(out/'target-tracking.pdf');plt.close(fig)


def compare(before,after,out):
    validate_identity(before,after)
    validate_design(before,after)
    out.mkdir(parents=True,exist_ok=False)
    runs={'before':load(before),'after':load(after)};rows=[];trace=[]
    evidence={directory:{r['ticks']:r for r in summarize(directory)[1]}for directory in [*before,*after]}
    captures={}
    for directory in [*before,*after]:
        events=[json.loads(line)for line in (directory/'calculations.jsonl').read_text().splitlines()]
        captures[directory]=[row for row in events if row['kind']=='capture']
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    cells=sorted(runs['after'])
    has_steps=any('-step-'in p['phase']for phases in runs['after'].values()for p,_,_ in phases)
    columns=3 if has_steps else 2
    fig,axes=plt.subplots(len(cells),columns,figsize=(6*columns,3*len(cells)),squeeze=False,layout='constrained')
    for axis_row,count in enumerate(cells):
        initial,initial_frames,_=next(p for p in runs['before'][count]if p[0]['phase'].endswith('-highlight'))
        center=float(np.median([math.log2(r['preview_light'])for r in initial_frames if r['seconds']>=initial['seconds']/2]))
        base_white=initial['white_luminance']
        for label in ('before','after'):
            phases=runs[label][count];previous=None;start=None
            for phase,frames,directory in phases:
                if phase['phase'].endswith('-multi'):continue
                if start is None:
                    start=frames[0]['ticks']
                target=center-math.log2(phase['white_luminance']/base_white)
                row=metrics(phase,frames,previous,target)
                phase_start=frames[0]['ticks']-frames[0]['seconds']*12_000_000
                row.update(demand_metrics([r for r in captures[directory]if r['phase']==phase['phase']],phase_start,phase['seconds']))
                previous=row;rows.append(dict(label=label,cells=count,**row))
                panel=0 if phase['phase'].endswith('-highlight') else (1 if '-step-'in phase['phase']else columns-1)
                x=[(r['ticks']-start)/12_000_000 for r in frames]
                y=[math.log2(r['preview_light'])-center for r in frames]
                ax=axes[axis_row,panel]
                ax.plot(x,y,color={'before':'#ce6f21','after':'#126fba'}[label],
                    label=label if not any(line.get_label()==label for line in ax.lines) else None,linewidth=1.)
                if label=='after':
                    ax.hlines(-math.log2(phase['white_luminance']/base_white),x[0],x[-1],color='#555',linestyle=':',linewidth=1.)
                if label=='after' and panel>0:
                    caption=('S1 hold'if phase['phase'].endswith('s1-held')else 'release')if '-s1-'in phase['phase']else f"radiance ×{phase['white_luminance']/base_white:g}"
                    ax.axvline(x[0],color='#bbb',linewidth=.6)
                    ax.text((x[0]+x[-1])/2,.98,caption,transform=ax.get_xaxis_transform(),ha='center',va='top',fontsize=8)
                for frame in frames:
                    trace.append(dict(evidence[directory][frame['ticks']],label=label,cells=count,
                        seconds=(frame['ticks']-start)/12_000_000,
                        focus_mm=frame['sensor']['focus_shift_mm'],aperture_squared=frame['sensor']['aperture_squared'],**frame['af']))
        for col in range(columns):
            axes[axis_row,col].set(xlabel='Seconds after HIGHLIGHT selection',ylabel=f'{count} cells: preview exposure (EV)')
            axes[axis_row,col].legend(loc='best')
        axes[axis_row,0].set_title('HIGHLIGHT selection and steady scene')
        if has_steps:axes[axis_row,1].set_title('Scene radiance steps')
        axes[axis_row,columns-1].set_title('AF half-press and release')
    fig.savefig(out/'before-after.png',dpi=160);fig.savefig(out/'before-after.pdf');plt.close(fig)
    plot_target_tracking(runs['after'],captures,out)
    phases=runs['after'][cells[0]]
    highlight=next((p,frames,directory)for p,frames,directory in phases if p['phase'].endswith('-highlight'))
    configuration=json.loads((highlight[2]/'feedback.json').read_text())['configuration']
    af_frames=[r for p,frames,_ in phases if '-s1-'in p['phase']for r in frames]
    if af_frames:
        reference=float(np.median([math.log2(r['preview_light'])for r in highlight[1]if r['seconds']>=highlight[0]['seconds']/2]))
        fig,axes=plt.subplots(4,2,figsize=(13,9),sharex='col',layout='constrained')
        for column,frames in enumerate((highlight[1],af_frames)):
            x=np.array([r['ticks']for r in frames]);x=(x-x[0])/12_000_000
            axes[0,column].plot(x,[r['exposure_ev']-reference for r in frames],label='sensor',color='#777')
            axes[0,column].plot(x,[math.log2(r['preview_light'])-reference for r in frames],label='preview',color='#126fba')
            axes[0,column].legend();axes[0,column].set_title('Comparison build: '+(f"HIGHLIGHT / PRE-AF {configuration['pre_af']}"if column==0 else 'S1 hold and release'))
            axes[1,column].step(x,[math.log2(r['digital_gain_q10']/1024)for r in frames],where='post')
            axes[2,column].plot(x,[math.log2(r['sensor']['aperture_squared'])for r in frames])
            axes[3,column].plot(x,[r['sensor']['focus_shift_mm']for r in frames])
            for row,label in enumerate(('Exposure relative to settled H (EV)','Frame digital gain (EV)','Physical aperture (Av)','Focus shift (mm)')):
                axes[row,column].set_ylabel(label);axes[row,column].grid(alpha=.2)
            axes[3,column].set_xlabel('Seconds after '+('HIGHLIGHT selection'if column==0 else 'half-press'))
        fig.savefig(out/'af-path.png',dpi=160);fig.savefig(out/'af-path.pdf');plt.close(fig)
    result=dict(inputs={label:[dict(path=str(d),sha256=digest(d/'feedback.json'))for d in directories]
        for label,directories in [('before',before),('after',after)]},phases=rows,
        target_definition='Fixed physical exposure: before HIGHLIGHT late median minus log2 radiance ratio. GR target: independent unfiltered evaluator mean on the current captured grids; compare commands and native source separately. Tolerance 0.05 EV.',
        analysis_sha256={name:digest(Path(__file__).with_name(name))for name in ('compare_exposure_feedback.py','analyze_exposure_feedback.py')},
        scope='Native AF-S point/PRE-AF scene steps and explicit S1; preview includes frame-latched digital gain. Dotted lines show ideal radiance-step exposure changes.')
    (out/'comparison.json').write_text(json.dumps(result,indent=2,allow_nan=False)+'\n')
    with (out/'trace.csv').open('w',newline='')as stream:
        writer=csv.DictWriter(stream,fieldnames=list(trace[0]));writer.writeheader();writer.writerows(trace)
    print(json.dumps(rows,indent=2))


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--before',nargs='+',type=Path,required=True)
    parser.add_argument('--after',nargs='+',type=Path,required=True)
    parser.add_argument('--out',type=Path,required=True)
    args=parser.parse_args();compare(args.before,args.after,args.out)
