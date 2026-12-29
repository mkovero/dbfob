# Headless build of the B1 case: freecadcmd export_all.py
# Builds make_case.py for each of PROCS (default "fdm sla"), prints its fit report and writes the STEP/STL exports next to it.
import json, os
import FreeCAD as App

CASE = os.path.dirname(os.path.abspath(__file__)) if '__file__' in globals() else os.getcwd()
for proc in os.environ.get('PROCS', 'fdm sla').split():
    ns = {'__name__': 'make_case', '__file__': os.path.join(CASE, 'make_case.py'), 'PROCESS': proc}
    exec(compile(open(os.path.join(CASE, 'make_case.py')).read(), 'make_case.py', 'exec'), ns)
    doc, report = ns['doc'], ns['report']
    if not os.environ.get('NO_EXPORT'):
        report['files'] = [os.path.basename(f) for f in ns['export'](doc, CASE)]
    if os.environ.get('ACOUSTIC_AIR') and proc == 'fdm':
        for r in (22, 35):                   # air around the nose, for acoustics/horn_3d.py
            ns['acoustic_air'](r).exportStep(os.environ['ACOUSTIC_AIR'] + f'-{r}.step')
    print('REPORT', json.dumps(report), flush=True)
