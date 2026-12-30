#!/usr/bin/env python3
"""Summarize native noisy-room traces and manual finite exposure differences.

Results are in EV. The scene-coordinate result subtracts the observed common
job-grid shift. Its derivative is reported alongside the unmodified native
result derivative. Manual neighboring shutter positions are finite differences,
not an infinitesimal derivative across a changing peak/tail branch.
"""
import argparse
from bisect import bisect_right
import csv
from hashlib import sha256
import json
import math
from pathlib import Path
import re

import numpy as np


def span(values):return max(values)-min(values) if len(values) else 0.


def spectrum(frames):
    if len(frames)<20:return None
    times=np.array([row['seconds']for row in frames]);values=np.array([row['exposure_ev']for row in frames])
    interval=float(np.median(np.diff(times)))
    if interval<=0:return None
    grid=np.arange(times[0],times[-1],interval);signal=np.interp(grid,times,values)
    signal-=np.polyval(np.polyfit(grid,signal,1),grid)
    if float(np.std(signal))<1e-6:return None
    power=np.abs(np.fft.rfft(signal*np.hanning(len(signal))))**2
    frequencies=np.fft.rfftfreq(len(signal),interval)
    band=np.flatnonzero((frequencies>=.5)&(frequencies<=2.))
    if not len(band):return None
    best=int(band[np.argmax(power[band])]);total=float(power[frequencies>0].sum())
    return dict(period_seconds=1/float(frequencies[best]),power_fraction=float(power[best]/total),
                band_hz=[.5,2.],detrended_rms_ev=float(np.std(signal)))


def summarize(directory):
    receipt=json.loads((directory/'feedback.json').read_text())
    if receipt['failure'] is not None:raise ValueError('Incomplete sweep: '+str(directory))
    frames=json.loads((directory/'frames.json').read_text())
    events=[json.loads(line)for line in (directory/'calculations.jsonl').read_text().splitlines()]
    summaries=[];trace=[]
    for phase in receipt['phases']:
        name=phase['phase'];selected=[row for row in frames if row['phase']==name]
        reports=[row for row in events if row['phase']==name and row['kind']=='report']
        captured=[row for row in events if row['phase']==name and row['kind']=='capture']
        start=selected[0]['ticks']-selected[0]['seconds']*12_000_000
        late=[row for row in selected if row['seconds']>=phase['seconds']/2]
        late_reports=[row for row in reports if row['ticks']>=start+phase['seconds']/2*12_000_000 and row['captured']]
        row=dict(phase,run=directory.name,receipt=str(directory/'feedback.json'),reports=len(reports),
            aperture_av_centi=float(np.median([r['program']['av_centi']for r in late])),
            aperture_control=receipt.get('configuration',{}).get('aperture'),
            sensor_aperture_squared=float(np.median([r['sensor']['aperture_squared']for r in late])),
            native_result_mean_ev=float(np.mean([r['result']/100 for r in late_reports])) if late_reports else None,
            shift_mean_ev=float(np.mean([r['shift']/100 for r in late_reports])) if late_reports else None,
            derive_levels=sorted({r['derive_level']for r in reports}),
            history_counts=sorted({r['count']for r in reports}),
            history_current_weights=sorted({r['current_weight']for r in reports}),
            program_component_spans_cEV={key:span([r['program'][key]for r in late])for key in ('av_centi','tv_centi','sv_centi')},
            preview_span_ev=span([math.log2(r['preview_light'])for r in late]),spectrum=spectrum(late))
        ages=[(r['ticks']-h['captured_tick'])/12_000_000 for r in late_reports for h in r['rows'] if h['captured_tick'] is not None]
        row['oldest_history_seconds']=max(ages) if ages else None
        row['max_history_source_span_cEV']=max((span([h['lane13_source']for h in r['rows']])for r in late_reports),default=0)
        row['peak_winner_changes']=sum(a['peak_indices']!=b['peak_indices']for a,b in zip(late_reports,late_reports[1:]))
        row['tail_count_changes']=sum(a['tail_counts']!=b['tail_counts']for a,b in zip(late_reports,late_reports[1:]))
        row['capture_enabled_counts']={str(value):sum(r['enabled']==value for r in captured)for value in sorted({r['enabled']for r in captured})}
        row['uniform_shift_violations']=sum(not r['uniform_shift']for r in reports)
        summaries.append(row)
        ticks=[r['ticks']for r in reports]
        capture_ticks=[r['ticks']for r in captured]
        for frame in selected:
            index=bisect_right(ticks,frame['ticks'])-1;report=reports[index] if index>=0 else None
            capture_index=bisect_right(capture_ticks,frame['ticks'])-1
            capture=captured[capture_index]if capture_index>=0 else None
            item=dict(run=directory.name,phase=name,seconds=frame['seconds'],frame=frame['frame'],ticks=frame['ticks'],
                exposure_ev=frame['exposure_ev'],preview_exposure_ev=math.log2(frame['preview_light']),
                sensor_seconds=frame['sensor']['exposure']['seconds'],
                sensor_analog_gain=frame['sensor']['exposure']['analog_gain'],
                sensor_aperture_squared=frame['sensor']['aperture_squared'],
                digital_gain_q10=frame['digital_gain_q10'],clip_fraction=frame['clip_fraction'],
                **{key:frame['program'][key]for key in ('av_centi','tv_centi','sv_centi')})
            for key in ('derive_level','result','stock','scene_result','shift','cursor','count','current_weight','mode','scene_mode','job_baseline','origin','captured'):
                item[key]=None if report is None else report.get(key)
            item['digital_gain_live_q10']=frame.get('digital_gain_live_q10')
            item['capture_ticks']=None if capture is None else capture['ticks']
            item['capture_source']=None if capture is None else capture.get('source_offset')
            item['capture_selected']=None if capture is None else capture.get('selected')
            item['calculation_ticks']=None if report is None else report['ticks']
            item['calculation_age_seconds']=None if report is None else (frame['ticks']-report['ticks'])/12_000_000
            item['calculation_grid_valid']=None if report is None else bool(report['captured'])
            item['oldest_history_seconds']=None if report is None else max(
                ((report['ticks']-h['captured_tick'])/12_000_000 for h in report['rows'] if h['captured_tick'] is not None),default=None)
            for key in ('mean','reference','peak16','peak12','peak8','tail','floor','brightness'):
                item[key]=None if report is None else report['detail'][key]
            trace.append(item)
    return summaries,trace


def derivatives(summaries):
    grouped={}
    for row in summaries:
        match=re.fullmatch(r'cells-(\d+)-manual-(.+)',row['phase'])
        if match and row.get('result_mean_ev') is not None:
            grouped.setdefault((row.get('run','input'),int(match[1])),[]).append(row)
    result=[]
    for (run,cells),rows in sorted(grouped.items()):
        rows.sort(key=lambda row:row['exposure_mean_ev'])
        for lower,upper in zip(rows,rows[1:]):
            delta=upper['exposure_mean_ev']-lower['exposure_mean_ev']
            slope=None if abs(delta)<.01 else (upper['result_mean_ev']-lower['result_mean_ev'])/delta
            native=None if abs(delta)<.01 else (upper['native_result_mean_ev']-lower['native_result_mean_ev'])/delta
            result.append(dict(run=run,cells=cells,lower=lower['phase'],upper=upper['phase'],delta_exposure_ev=delta,
                d_scene_result_d_exposure=slope,d_native_result_d_exposure=native,
                loop_gain=None if slope is None else -slope,well_separated=abs(delta)>=.25,
                settled_endpoints=all(r.get('exposure_span_ev',0)<=.05 for r in (lower,upper)),
                lower_adc_clip_fraction=lower['clip_fraction_mean'],upper_adc_clip_fraction=upper['clip_fraction_mean']))
    return result


def analyze(directories,output):
    output.mkdir(parents=True,exist_ok=False);summaries=[];trace=[]
    for directory in directories:
        rows,frames=summarize(directory);summaries.extend(rows);trace.extend(frames)
    result=dict(inputs=[dict(path=str(p),sha256=sha256((p/'feedback.json').read_bytes()).hexdigest())for p in directories],
        phases=summaries,finite_differences=derivatives(summaries))
    (output/'analysis.json').write_text(json.dumps(result,indent=2,allow_nan=False)+'\n')
    with (output/'trace.csv').open('w',newline='')as stream:
        if trace:
            writer=csv.DictWriter(stream,fieldnames=list(trace[0]));writer.writeheader();writer.writerows(trace)
    # Exportable scientific figure, separate from native execution artifacts.
    import matplotlib
    matplotlib.use('Agg')
    import matplotlib.pyplot as plt
    fig,axes=plt.subplots(2,1,figsize=(11,7),layout='constrained')
    for run,name in dict.fromkeys((row['run'],row['phase'])for row in trace):
        rows=[row for row in trace if row['phase']==name and row['run']==run]
        if name.endswith('-highlight'):
            times=[row['seconds']for row in rows];exposure=[row['exposure_ev']for row in rows]
            center=float(np.mean(exposure[len(exposure)//2:]))
            suffix=' (boot ISO)' if 'autoiso'in run else ' (centered crest)' if 'centered'in run else ''
            axes[0].plot(times,np.array(exposure)-center,label=name+suffix)
    axes[0].set(xlabel='Seconds after HIGHLIGHT selection',ylabel='Sensor exposure relative to late mean (EV)')
    if axes[0].lines:axes[0].legend()
    groups=sorted({(row['run'],int(re.match(r'cells-(\d+)',row['phase'])[1]))for row in summaries if '-manual-'in row['phase']})
    for run,cells in groups:
        rows=sorted((r for r in summaries if r['run']==run and r['phase'].startswith(f'cells-{cells}-manual-')),key=lambda r:r['exposure_mean_ev'])
        if rows:axes[1].plot([r['exposure_mean_ev']for r in rows],[r['result_mean_ev']for r in rows],'.-',label=f"{cells} cells, ring {rows[0]['aperture_control']}")
    axes[1].set(xlabel='Measured manual sensor exposure (EV)',ylabel='Scene-coordinate evaluator result (EV)')
    if axes[1].lines:axes[1].legend(fontsize=8,ncol=2)
    fig.savefig(output/'feedback.png',dpi=160);plt.close(fig)
    print(json.dumps(dict(analysis=str(output/'analysis.json'),frames=len(trace),finite_differences=result['finite_differences']),indent=2))


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('directories',type=Path,nargs='+')
    parser.add_argument('--out',type=Path,required=True);args=parser.parse_args();analyze(args.directories,args.out)
