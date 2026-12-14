"""Drive the native Spore entry and the First Season with real window input."""
import argparse
import ctypes as ct
from ctypes import wintypes as wt
import json
import math
import os
from pathlib import Path
import time
from types import SimpleNamespace

from game_e2e import BackgroundCanvas, registration_dialog_scale

MENU = ('opener','new','continue_game','legacy_entry')
NUMERICAL = ('chapter','intro','moving','remaining','organ','relocated','delta','terrace','refuge',
             'flooded','elapsed','selected','stray','width','height','need','need_met',
             'convoy_route','convoy_leg','convoy_progress','native_skin',
             'editing','palette','parts','selected_part','part_scale','first_scale','px','py','pz','ex','ey','ez','tx','ty','tz')
ACTIONS = ('thaw','delta_priority','split','terrace_priority','roots_trail','roots_spillway',
           'membrane','store','release','advance','return_home','relocate','resolve','move_to_refuge',
           'choose_ford','choose_ridge','found_colony','plant_orchard','build_home')
EDITOR = ('palette0','palette1','palette2','eye','mouth','nose','crest','reservoir','bridge_root','turn_left','turn_right','narrow','wide','mirror','remove','undo','begin')
CONTROLS = ('intro_next','intro_skip','ridge_region') + ACTIONS + EDITOR
EVOLUTION = ('evolution','voyage','course','star','voyage_progress','storage','crew_sheltered','map_open','map_rotation','save_retry')
VOYAGE_CONTROLS = ('edit_face','course_map','surface','shadow','sunlit','impulse','cold','warm','select_star',
                   'prepare_voyage','rescue_captain','continue_planet')
FLIGHT = ('flight_phase','flight_organ','flight_star','flight_x','flight_y','flight_tx','flight_ty','flight_range',
          'flight_hold','flight_count','flight_score','flight_can_rescue','flight_retry')
FLIGHT_CONTROLS = ('flight_pulse','flight_roots','flight_membrane','flight_rescue','flight_continue',
                   'flight_edit','flight_cold','flight_warm')

def coordinates(value):
    return None if value=='-' else tuple(map(float,value.split(',')))

def orientation(row):
    dx,dy,dz=row.ex-row.tx,row.ey-row.ty,row.ez-row.tz
    return math.atan2(dy,dx),math.atan2(dz,math.hypot(dx,dy))

def read_row(line):
    fields=line.rstrip().split('\t')
    numerical_end=10+len(NUMERICAL)
    control_end=numerical_end+len(CONTROLS)
    evolution_end=control_end+len(EVOLUTION)
    voyage_end=evolution_end+len(VOYAGE_CONTROLS)
    flight_end=voyage_end+len(FLIGHT)
    if len(fields) not in (control_end,voyage_end,flight_end+len(FLIGHT_CONTROLS)):
        return None
    return SimpleNamespace(tick=int(fields[0]),event=fields[1],active=int(fields[2]),
                           legacy=int(fields[3]),rendered=int(fields[4]),fast=int(fields[5]),
                           **dict(zip(MENU,map(coordinates,fields[6:10]))),
                           **dict(zip(NUMERICAL,map(float,fields[10:numerical_end]))),
                           **dict(zip(CONTROLS,map(coordinates,fields[numerical_end:control_end]))),
                           **dict(zip(EVOLUTION,map(float,fields[control_end:evolution_end]))),
                           **dict(zip(VOYAGE_CONTROLS,map(coordinates,fields[evolution_end:voyage_end]))),
                           **dict(zip(FLIGHT,map(float,fields[voyage_end:flight_end]))),
                           **dict(zip(FLIGHT_CONTROLS,map(coordinates,fields[flight_end:]))))

class Driver(BackgroundCanvas):
    def mouse(self,message,x,y,state=0):
        self.check_target()
        xy=(int(x)&0xffff)|((int(y)&0xffff)<<16)
        if not self.u.PostMessageW(self.hwnd,message,state,xy):
            raise ct.WinError(ct.get_last_error())

    def wheel(self,x,y,delta):
        location=wt.POINT(int(x),int(y))
        self.u.ClientToScreen.argtypes=[wt.HWND,ct.POINTER(wt.POINT)]
        if not self.u.ClientToScreen(self.hwnd,ct.byref(location)):
            raise ct.WinError(ct.get_last_error())
        self.mouse(0x20a,location.x,location.y,(delta&0xffff)<<16)

    def drag(self,start,end):
        self.mouse(0x204,*start,2)
        for i in range(1,12):
            point=tuple(a+(b-a)*i/11 for a,b in zip(start,end))
            self.mouse(0x200,*point,2)
            time.sleep(.035)
        self.mouse(0x205,*end)

    def place_part(self,start,end):
        self.mouse(0x201,*start,1)
        for i in range(1,10):
            point=tuple(a+(b-a)*i/9 for a,b in zip(start,end))
            self.mouse(0x200,*point,1)
            time.sleep(.045)
        self.mouse(0x202,*end)

class Test:
    def __init__(self,args):
        self.args=args
        self.output=Path(args.output)
        self.output.mkdir(parents=True,exist_ok=True)
        self.directory=Path(os.environ['LOCALAPPDATA'])/'SporeLivingPlanet'
        self.path=self.directory/'first-season-session.tsv'
        self.offset=self.path.stat().st_size if self.path.exists() else 0
        self.canvas=Driver(args.pid,self.directory,time.monotonic()+1500)
        self.report={'passed':False,'steps':[],'method':'Spore Canvas window mouse and keyboard events'}
        self.state=None
        self.events={}
        self.allow_save_failure=False
        self.start=time.monotonic()

    def row(self):
        if not self.path.exists():
            return self.state
        with self.path.open('r',encoding='utf-8') as file:
            file.seek(self.offset)
            for line in file:
                state=read_row(line)
                if state:
                    assert state.event!='invalid_save' and (state.event!='save_failed' or self.allow_save_failure),vars(state)
                    assert state.stray==0,vars(state)
                    self.events[state.event]=state.tick
                    self.state=state
            self.offset=file.tell()
        return self.state

    def wait(self,description,predicate,timeout=18):
        deadline=time.monotonic()+timeout
        while time.monotonic()<deadline:
            self.canvas.check_target()
            row=self.row()
            if row and predicate(row):
                return row
            time.sleep(.07)
        raise TimeoutError(description,vars(self.state) if self.state else None)

    def screenshot(self,label):
        row=self.row()
        self.canvas.image().save(self.output/(label+'.png'))
        self.report['steps'].append({'checkpoint':label,'real_s':round(time.monotonic()-self.start,2),**vars(row)})
        print(label,row.chapter,round(row.elapsed,1),flush=True)

    def menu(self):
        deadline=time.monotonic()+95
        while time.monotonic()<deadline:
            row=self.row()
            if not row or row.active or row.event!='menu':
                time.sleep(.3)
                continue
            image=self.canvas.image()
            scale=registration_dialog_scale(image)
            if scale:
                def at(dx,dy):
                    return round(image.width/2+dx*scale),round(image.height/2+dy*scale)
                r,g,b=image.getpixel(at(237,42))
                target=at(221,42) if r>110 and g>85 and b<95 else at(355,-225)
                self.canvas.click_point(*target)
                time.sleep(.7)
                continue
            if row.opener:
                return row
            time.sleep(.3)
        raise TimeoutError('The galaxy entry did not become available')

    def open(self,entry):
        menu=self.menu()
        if not getattr(menu,entry):
            self.canvas.click_point(*menu.opener)
        row=self.wait('visible '+entry,lambda r:getattr(r,entry) is not None)
        self.canvas.click_point(*getattr(row,entry))

    def action(self,name):
        row=self.wait('available '+name,lambda r:getattr(r,name) is not None,55)
        self.canvas.click_point(*getattr(row,name))
        return row

    def window(self,resume=False):
        before=self.action('advance')
        self.wait('motion started',lambda r:r.moving,5)
        if resume:
            underway=self.wait('caravan moves on the first leg',
                                     lambda r:r.moving and .14<=r.convoy_progress<=.5,25)
            self.canvas.tap('ESC')
            self.menu()
            self.open('continue_game')
            restored=self.wait('continue resumes the active caravan',
                                    lambda r:r.active and r.chapter==7 and r.moving,30)
            assert restored.convoy_route==underway.convoy_route and restored.convoy_leg==underway.convoy_leg
            assert restored.convoy_progress>=underway.convoy_progress-.02
        return self.wait('completed water pulse',lambda r:not r.moving and
                         (r.chapter!=before.chapter or r.remaining!=before.remaining),75)

    def ready_at(self,chapter):
        return self.wait('start chapter '+str(chapter),lambda r:r.chapter==chapter and not r.moving,60)

    def test(self):
        candidates=self.canvas.candidates()
        if not candidates:
            raise RuntimeError('Spore must already be open with recording QA enabled')
        _,self.canvas.hwnd,self.canvas.pid=candidates[0]
        self.menu()
        self.screenshot('00-cold-entry')
        if self.args.continue_legacy:
            if self.args.hotkey:
                self.canvas.tap('F8')
            else:
                self.open('continue_game')
        elif self.args.hotkey:
            self.canvas.tap('F9')
        else:
            self.open('new')
        intro=self.wait('first intro page',lambda r:r.active and not r.editing and r.intro==0,24)
        self.start=time.monotonic()
        self.report['accelerated']=bool(intro.fast)
        self.screenshot('01-intro')
        # Wait beyond an old subtitle chunk. The new dialogue stays put.
        time.sleep(7 if not intro.fast else .5)
        assert self.row().intro==0
        for page in (1,2,-1):
            if page!=2:
                self.canvas.click_point(*self.row().intro_next)
            else:
                self.canvas.tap('ENTER')
            self.wait('intro page',lambda r:r.intro==page)
        editor=self.wait('planet editor opens from the galaxy',lambda r:r.active and r.editing and r.rendered>4,25)
        from_editor=time.monotonic()
        if self.args.expect_size:
            assert (editor.width,editor.height)==tuple(int(value) for value in self.args.expect_size.split('x'))
        self.wait('native Spore atlas loaded',lambda r:r.native_skin==1,12)
        self.screenshot('00-editor-before')
        def open_tab(index, control):
            scale=min(editor.width/1200,editor.height/680)
            x=28+index%2*120+57
            y=72+index//2*37+16
            self.canvas.click_point((editor.width-1200*scale)/2+x*scale,(editor.height-680*scale)/2+y*scale)
            self.wait('category '+control,lambda r:getattr(r,control) is not None)
        open_tab(3,'palette0')
        palette=2 if self.args.hotkey else 1
        self.action('palette'+str(palette))
        self.wait('choose planetary terrain color',lambda r:r.palette==palette)
        open_tab(0,'eye')
        first=(editor.width*.46,editor.height*.40)
        moved=(editor.width*.44,editor.height*.38)
        self.canvas.place_part(self.row().eye,first)
        self.wait('first eye attached',lambda r:r.parts==1)
        self.canvas.place_part(first,moved)
        self.canvas.wheel(*moved,120)
        self.wait('moved eye enlarged',lambda r:r.parts==1 and r.first_scale>1)
        for count,(name,x,y) in enumerate([('eye',.55,.40),('mouth',.50,.50),('crest',.50,.32)],2):
            if name!='eye':open_tab(1 if name=='mouth' else 2,name)
            self.canvas.place_part(getattr(self.row(),name),(editor.width*x,editor.height*y))
            self.wait(name+' attached',lambda r:r.parts==count)
        self.screenshot('00-editor')
        if self.args.resume_midway:
            self.action('remove')
            self.wait('only selected part removed',lambda r:r.parts==3)
            self.canvas.place_part(self.row().nose,(editor.width*.50,editor.height*.44))
            self.wait('nose attached',lambda r:r.parts==4)
            self.canvas.tap('ESC')
            self.open('continue_game')
            draft=self.wait('restored the planet editor draft',lambda r:r.active and r.editing,24)
            assert draft.palette==palette and draft.parts==4 and draft.first_scale>1
        self.action('begin')
        self.ready_at(0)
        self.wait('intro camera is back above the playable coast',lambda r:r.ex>3.48)
        self.screenshot('02-first-goal')

        before=self.row()
        x,y=before.width*.54,before.height*.42
        yaw,pitch=orientation(before)
        self.canvas.drag((x,y),(x,y+138))
        straight=self.wait('downward drag increases pitch',lambda r:orientation(r)[1]>pitch+.35)
        assert abs(orientation(straight)[0]-yaw)<.004,vars(straight)
        self.canvas.tap('R')
        before=self.row()
        self.canvas.wheel(x,y,120)
        first=self.wait('zoom to surface',lambda r:math.dist((r.ex,r.ey,r.ez),(before.ex,before.ey,before.ez))>.3)
        yaw,pitch=orientation(first)
        self.canvas.drag((x,y),(x,y+105))
        straight=self.wait('vertical drag after a pointed zoom',lambda r:orientation(r)[1]>pitch+.21)
        assert abs(orientation(straight)[0]-yaw)<.004,vars(straight)
        self.canvas.drag((x,y),(x+105,y-38))
        drag=self.wait('diagonal drag changes yaw',lambda r:abs(orientation(r)[0]-orientation(straight)[0])>.15)
        assert math.dist((first.px,first.py,first.pz),(drag.px,drag.py,drag.pz))<.0001
        self.screenshot('03-drag-and-zoom')
        self.canvas.tap('R')
        if self.args.expect_size=='1280x720':
            self.canvas.click_point(671,246)
            self.wait('mouse clicked the icy ridge on the actual globe',lambda r:r.selected==2)
            self.canvas.tap('1')
            self.wait('keyboard returned to the landing site',lambda r:r.selected==0)
        self.action('ridge_region')
        self.wait('mouse selected the icy ridge',lambda r:r.selected==2)
        self.action('thaw')
        self.ready_at(1)
        self.screenshot('04-water-arrived')
        self.action('split')
        self.window()
        self.window()
        self.ready_at(2)
        self.action(self.args.organ)
        self.screenshot('05-evolution')
        for i,route in enumerate(('delta_priority','terrace_priority','split','delta_priority')):
            self.action(route)
            if self.args.organ=='membrane':
                self.action('store' if i%2==0 else 'release')
            self.window()
        self.ready_at(3)
        for route in ('split','delta_priority','terrace_priority','delta_priority','split','delta_priority'):
            self.action(route)
            self.window()
        self.ready_at(4)
        self.action('split' if self.args.organ=='roots_trail' else 'delta_priority')
        if self.args.organ=='roots_trail':
            self.action('move_to_refuge')
        for i in range(3):
            if self.args.organ=='membrane':
                self.action('store')
            if i==0:
                self.screenshot('06-forecast')
            self.window()
        row=self.ready_at(5)
        if row.refuge:
            self.action('relocate')
        self.window()
        self.window()
        self.ready_at(7)
        ridge_route=self.args.organ=='roots_trail'
        self.action('choose_ridge' if ridge_route else 'choose_ford')
        self.wait('route selected',lambda r:r.convoy_route==(2 if ridge_route else 1))
        self.screenshot('07-convoy-start')
        routes=(('terrace_priority','split','delta_priority','terrace_priority','split') if ridge_route else
                ('terrace_priority','delta_priority','terrace_priority','split','delta_priority'))
        for leg,route in enumerate(routes):
            self.action(route)
            if leg==2:
                self.screenshot('08-convoy-crossing')
            self.window(resume=self.args.resume_midway and leg==0)
        end=self.ready_at(6)
        assert end.delta+end.terrace+end.refuge==8
        assert bool(end.relocated)==(self.args.organ=='roots_trail'),vars(end)
        self.report['to_epilogue_s']=round(time.monotonic()-self.start,2)
        self.report['editor_to_epilogue_s']=round(time.monotonic()-from_editor,2)
        self.screenshot('09-epilogue')
        self.canvas.tap('ENTER')
        time.sleep(.5)
        assert self.row().chapter==6 and not self.row().moving
        self.canvas.tap('ESC')
        self.menu()
        self.open('continue_game')
        resumed=self.wait('continue preserves epilogue',lambda r:r.active and r.chapter==6 and r.intro==-1,25)
        assert resumed.convoy_route==end.convoy_route and resumed.relocated==end.relocated
        assert resumed.palette==palette and resumed.parts==4 and resumed.first_scale>1
        self.screenshot('10-loaded')
        self.canvas.tap('ESC')
        self.menu()
        self.report['passed']=True

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--pid',type=int,required=True)
    parser.add_argument('--organ',choices=('membrane','roots_trail','roots_spillway'),required=True)
    parser.add_argument('--hotkey',action='store_true')
    parser.add_argument('--continue-legacy',action='store_true',
                        help='play the latest QA slot, a classic campaign saved at the first intro page')
    parser.add_argument('--resume-midway',action='store_true')
    parser.add_argument('--expect-size',choices=('1280x720','960x540'))
    parser.add_argument('--output',required=True)
    run=Test(parser.parse_args())
    try:
        run.test()
    except Exception as exc:
        run.report['error']=str(exc)
        print(repr(exc),flush=True)
        try:run.screenshot('failure')
        except Exception:pass
    finally:
        (run.output/'results.json').write_text(json.dumps(run.report,indent=2),encoding='utf-8')
    return 0 if run.report['passed'] else 1
if __name__=='__main__':
    raise SystemExit(main())
