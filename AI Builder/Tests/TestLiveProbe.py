"""Live-client protocol and image checks without a running engine/GPU."""
from pathlib import Path
from unittest.mock import patch
import importlib.util
import json
import tempfile
import threading
import time
import unittest

root=Path(__file__).resolve().parents[2]
spec=importlib.util.spec_from_file_location('live_probe',root/'UtilitiesTools/LiveProbe.py')
live=importlib.util.module_from_spec(spec)
spec.loader.exec_module(live)


class LiveTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory(prefix='Live probe space ')
        self.addCleanup(self.temp.cleanup)
        self.root=Path(self.temp.name)
        self.profile=json.loads((root/'AI Builder/Profiles/ssr-room.json').read_text(encoding='utf-8'))

    def test_cuda_diagnostic_modes(self):
        self.profile.update(scene='Default',pause_simulation=False,variants=[dict(name='check',settings={})],
                            temporary_prefabs=[dict(name='Sphere',position=[0,2,0])])
        self.profile.pop('comparison',None)
        for mode in ('sync','sync_no_pairs','async','async_no_pairs'):
            live.validate_profile(dict(self.profile,cuda_diagnostics=mode))
        with self.assertRaises(ValueError):live.validate_profile(self.profile)
        self.profile.update(cuda_diagnostics='sync')
        for change in (dict(cuda_diagnostics='invalid'),dict(pause_simulation=True),
                       dict(temporary_prefabs=self.profile['temporary_prefabs']*33),
                       dict(variants=self.profile['variants']*2),dict(scene='Other')):
            with self.assertRaises(ValueError):live.validate_profile({**self.profile,**change})

    def test_cloth_tuning_only_applies_to_stack(self):
        self.profile.update(scene='ClothMaterials',pause_simulation=False,cloth_tuning='8x2',
                            variants=[dict(name='stack',settings={})])
        self.profile.pop('comparison',None)
        with self.assertRaises(ValueError):live.validate_profile(self.profile)
        self.profile['cloth_stack']='geometry'
        live.validate_profile(self.profile)
        self.profile['cloth_tuning']='0x0'
        with self.assertRaises(ValueError):live.validate_profile(self.profile)

    def test_preview_prefab(self):
        self.profile.update(preview_prefab=dict(name='CarConcept',position=[0,1,2]),pause_simulation=True)
        live.validate_profile(self.profile)
        self.profile['preview_prefab']['panel']=True
        live.validate_profile(self.profile)
        self.profile['preview_prefab']['panel']='yes'
        with self.assertRaises(ValueError):live.validate_profile(self.profile)
        self.profile['preview_prefab']['panel']=True
        self.profile['pause_simulation']=False
        with self.assertRaises(ValueError):live.validate_profile(self.profile)
        self.profile.update(pause_simulation=True,preview_prefab=dict(name='x',position=[0]))
        with self.assertRaises(ValueError):live.validate_profile(self.profile)

    def test_pom_shadow_boolean(self):
        for value in (True,False):live.validate_settings({'terrain_pom_shadows':value})
        for value in (0,1,0.0,'false',None):
            with self.subTest(value=value),self.assertRaises(ValueError):live.validate_settings({'terrain_pom_shadows':value})

    def test_sky_environment(self):
        for value in ('sky','spongebob','museum'):live.validate_settings({'sky_environment':value})
        for value in ('unknown',0,True,None,[]):
            with self.subTest(value=value),self.assertRaises(ValueError):live.validate_settings({'sky_environment':value})

    def test_fog_reference(self):
        live.validate_settings(dict(fog=True,fog_reference=True,fog_adaptive=True))
        with self.assertRaises(ValueError):live.validate_settings(dict(fog_reference=1))

    def test_ray_controls(self):
        live.validate_settings(dict(ray_diagnostics=True,ray_resolution=.25,ray_samples=32,
                                    ray_bounces=4,ray_gi_samples=1))
        for k,v in [('ray_denoise',False),('ray_reuse',True),('ray_resolution',.24),('ray_bounces',5),('ray_samples',True),
                    ('ray_diagnostics',1),('ray_samples',1.5),('ray_gi_samples',0)]:
            with self.subTest(key=k),self.assertRaises(ValueError):live.validate_settings({k:v})
        live.validate_objects([dict(name='volume',material=dict(transmission=0,volume_scatter=1,clearcoat=.5))])
        with self.assertRaises(ValueError):live.validate_objects([dict(name='volume',material=dict(transmission=2))])

    def test_gi_modes(self):
        for value in ('per_pixel','radiance_cascades'):live.validate_settings({'gi_mode':value})
        for value in ('unknown',0,True,None,[]):
            with self.subTest(value=value),self.assertRaises(ValueError):live.validate_settings({'gi_mode':value})

    def test_anisotropic_filtering(self):
        for value in (1,2,4,8,16):live.validate_settings({'anisotropic_filtering':value})
        for value in (0,3,32,True,8.0,'8'):
            with self.subTest(value=value), self.assertRaises(ValueError):live.validate_settings({'anisotropic_filtering':value})

    def test_profile_validation(self):
        live.validate_profile(self.profile)
        for key,value in [('sample_frames',False),('timeout_seconds',999),('warmup_frames',2.5)]:
            with self.subTest(key=key):
                bad=dict(self.profile,**{key:value})
                with self.assertRaises(ValueError):live.validate_profile(bad)

    def test_terrain_brush_validation(self):
        edit={'name':'Ground','terrain':{'layer':13,'position':[0,0,0],'radius':12,'pom':True,'height_meters':.12,'tile_meters':4,'roughness_scale':.2,'roughness_offset':-.1,'normal_strength':2}}
        live.validate_objects([edit])
        for key,value in [('layer',16),('layer',True),('radius',1000),('pom','yes'),('position',[0,0]),('displacement',True),('height_meters',-1),('height_meters',3),('height_meters','bad'),('tile_meters',0),('roughness_scale',3),('roughness_offset',-2),('normal_strength',5),('normal_strength',True),('normal_follow_height','yes'),('normal_follow_height',True)]:
            with self.subTest(key=key,value=value):
                invalid=json.loads(json.dumps(edit));invalid['terrain'][key]=value
                with self.assertRaises((ValueError,TypeError)):live.validate_objects([invalid])

    def test_duplicate_and_invalid_variant(self):
        self.profile['variants'][1]['name']=self.profile['variants'][0]['name']
        with self.assertRaises(ValueError):live.validate_profile(self.profile)

    def test_discovery_filters_stale_and_malformed(self):
        for pid,stamp in [('1',10000),('2',1000)]:
            folder=self.root/pid;folder.mkdir()
            live.atomic_json(folder/'status.json',dict(protocol=2,heartbeat_ms=stamp,session='a'))
        bad=self.root/'3';bad.mkdir();(bad/'status.json').write_text('partial')
        self.assertEqual([s['pid'] for s in live.discover(self.root,now=11000)],[1])

    def fixture(self,control=0,effect=50):
        variants=[]
        for i,config in enumerate(self.profile['variants']):
            color=10 if i==0 else effect if i==1 else 10+control
            (self.root/(str(i)+'.ppm')).write_bytes(b'P6\n2 2\n255\n'+bytes([color])*12)
            variants.append(dict(config,samples=self.profile['sample_frames'],observed_passes=[name for name,value in config.get('expected_passes',{}).items() if value]))
        return dict(profile=self.profile,variants=variants)

    def test_comparison_and_png(self):
        result=live.compare(self.fixture(),self.root)
        self.assertEqual(result['status'],'passed')
        self.assertEqual(result['repeat_reference_mae_8bit'],0)
        self.assertTrue((self.root/'comparison.png').read_bytes().startswith(b'\x89PNG'))

    def test_drift_or_no_effect_is_not_pass(self):
        self.assertEqual(live.compare(self.fixture(control=10),self.root)['status'],'inconclusive')
        self.assertEqual(live.compare(self.fixture(effect=10),self.root)['status'],'inconclusive')

    def test_gpu_drift_is_inconclusive_not_negative_cost(self):
        result=self.fixture()
        for v,mean in zip(result['variants'],[18,2,1]):
            v['timings']={'scene_gpu':{'count':120,'mean_ms':mean}}
        comparison=live.compare(result,self.root)
        self.assertEqual(comparison['performance']['status'],'inconclusive')
        self.assertIsNone(comparison['performance']['gpu_delta_ms'])
        result['variants'][0]['timings']['scene_gpu']['mean_ms']=1
        self.assertEqual(live.compare(result,self.root)['performance']['gpu_delta_ms'],1)

    def test_missing_results_and_truncated_image(self):
        result=self.fixture();result['variants'].pop()
        with self.assertRaises(ValueError):live.compare(result,self.root)
        (self.root/'bad.ppm').write_bytes(b'P6\n2 2\n255\nabc')
        with self.assertRaises(ValueError):live.read_ppm(self.root/'bad.ppm')

    def test_real_mailbox_transaction_and_lock_cleanup(self):
        endpoint=self.root/'123';endpoint.mkdir()
        status=dict(protocol=2,heartbeat_ms=time.time()*1000,session='fixed-session',busy=False,pid=123,endpoint=str(endpoint))
        live.atomic_json(endpoint/'status.json',status)
        profile_path=self.root/'profile.json';live.atomic_json(profile_path,self.profile)
        errors=[]
        def server():
            try:
                deadline=time.monotonic()+3
                while not (endpoint/'request.json').exists():
                    if time.monotonic()>deadline:raise TimeoutError('No request')
                    time.sleep(.005)
                request=live.read_json(endpoint/'request.json')
                destination=endpoint/'runs'/request['id'];destination.mkdir(parents=True)
                result=self.fixture()
                for i in range(3):
                    (destination/(str(i)+'.ppm')).write_bytes((self.root/(str(i)+'.ppm')).read_bytes())
                    (destination/(str(i)+'.csv')).write_text('frame_ms\n1\n')
                live.atomic_json(endpoint/'response.json',dict(result,id=request['id'],session='fixed-session',status='completed'))
            except Exception as error:errors.append(error)
        thread=threading.Thread(target=server);thread.start()
        try:
            with patch.object(live,'discover',return_value=[status]):
                self.assertEqual(live.run_profile(profile_path,self.root/'report',123),0)
        finally:thread.join(timeout=4)
        self.assertEqual(errors,[])
        self.assertFalse((endpoint/'client.lock').exists())
        self.assertEqual(live.read_json(self.root/'report/result.json')['status'],'completed')

    def test_existing_report_is_not_modified(self):
        endpoint=self.root/'123';endpoint.mkdir()
        status=dict(protocol=2,heartbeat_ms=time.time()*1000,session='fixed',busy=False,pid=123,endpoint=str(endpoint))
        report=self.root/'existing';report.mkdir();(report/'result.json').write_text('previous report')
        profile=self.root/'profile.json';live.atomic_json(profile,self.profile)
        with patch.object(live,'discover',return_value=[status]):
            with self.assertRaises(FileExistsError):live.run_profile(profile,report,123)
        self.assertEqual((report/'result.json').read_text(),'previous report')
        self.assertFalse((report/'failure.json').exists())
        self.assertFalse((endpoint/'client.lock').exists())
        self.assertFalse((endpoint/'request.json').exists())

    def test_general_settings_single_capture_and_route(self):
        profile=json.loads((root/'AI Builder/Profiles/camera-route.json').read_text(encoding='utf-8'))
        live.validate_profile(profile)
        profile['variants'][0]['camera_path'][1]['t']=0
        with self.assertRaises(ValueError):live.validate_profile(profile)
        live.validate_settings({'ao':True,'ssgi':False,'ssr_quality':2,'exposure':1,'aa':'taa'})
        with self.assertRaises(ValueError):live.validate_settings({'execute':True})

    def test_unknown_fields_and_bad_comparison_fail(self):
        bad=dict(self.profile,unsupported=True)
        with self.assertRaises(ValueError):live.validate_profile(bad)
        self.profile['comparison']['candidate']=99
        with self.assertRaises(ValueError):live.validate_profile(self.profile)

    def test_capture_without_comparison_is_not_correctness_pass(self):
        result=self.fixture();result['profile']=dict(self.profile);result['profile'].pop('comparison')
        self.assertEqual(live.compare(result,self.root)['status'],'captured')

    def test_transient_windows_sharing_violation_is_retried(self):
        path=self.root/'status.json'
        with patch.object(Path,'read_text',side_effect=[PermissionError('sharing violation'),'{"ok":true}']):
            self.assertTrue(live.read_json(path)['ok'])

    def test_atomic_request_retries_transient_file_ownership(self):
        real_replace=live.os.replace;attempts=[]
        def replace(source,target):
            attempts.append(1)
            if len(attempts)==1:raise PermissionError('sharing violation')
            return real_replace(source,target)
        target=self.root/'request.json'
        with patch.object(live.os,'replace',side_effect=replace):live.atomic_json(target,{'ok':True})
        self.assertEqual(len(attempts),2)
        self.assertTrue(live.read_json(target)['ok'])

    def test_multiple_engines_requires_pid(self):
        profile_path=self.root/'profile.json';live.atomic_json(profile_path,self.profile)
        with patch.object(live,'discover',return_value=[dict(pid=1),dict(pid=2)]):
            with self.assertRaises(ValueError):live.run_profile(profile_path,self.root/'unused')


if __name__=='__main__':unittest.main()
