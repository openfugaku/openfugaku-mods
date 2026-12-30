"""Validated UI observations survive host key/portable-checkpoint boundaries."""
from copy import deepcopy
import json
import tempfile
import unittest
from decomp.mods.lib.menu.tests.conformance.checks import carried_scene_return,idle


class SceneProofTests(unittest.TestCase):
    def proof(self):
        state=dict(sender_token=26,consumer_token=26,packet_token=26,sender_command=0x41e9,
                   copied_command=0x41e9,menu_pointer=0xa9cc2c,cursor=18,subcursor=17,
                   current_page=0xe3,ui_mode=3,initialized=1,pending_render=0,batch_busy=0,
                   commands_dirty=0,batch_callback=0,display_pending=0,ui_busy=0,ui_pending=0,
                   tasks={'uilib':{'status':1}},graphics=dict(started=721,completed=721,acknowledgments=721,
                   busy=False,command_pending=False,status=0,
                   last_copy={'completed_job':721,'destination':'0x2847000','bytes':1382400,'sha256':'hash'}))
        returned=deepcopy(state);returned['graphics']['started']=713
        proof=dict(passed=True,after=state,construction_return=returned,
                   publication={'destination':'0x2847000','bytes':1382400,'sha256':'hash'},
                   stability={'checked':True,'masks':[]})
        return proof,deepcopy(state)

    def test_exact_saved_scene_needs_no_redundant_construction(self):
        proof,state=self.proof()
        self.assertFalse(idle(state))  # Host observation was discarded.
        witness=carried_scene_return(proof,state)
        self.assertEqual(witness,proof['construction_return'])
        self.assertTrue(idle(state,witness))

    def test_new_context_or_copy_cannot_reuse_old_observation(self):
        for field in ('sender_token','consumer_token','packet_token','sender_command','copied_command',
                      'menu_pointer','cursor','subcursor','current_page','ui_mode'):
            proof,state=self.proof();state[field]+=1
            self.assertIsNone(carried_scene_return(proof,state),field)
        for field in ('completed_job','destination','bytes','sha256'):
            proof,state=self.proof();state['graphics']['last_copy'][field]='changed'
            self.assertIsNone(carried_scene_return(proof,state),field)

    def test_dirty_or_busy_current_state_still_fails_idle(self):
        for field in ('commands_dirty','batch_busy','batch_callback','display_pending','ui_pending','ui_busy'):
            proof,state=self.proof();state[field]=1
            self.assertFalse(idle(state,carried_scene_return(proof,state)),field)

    def test_failed_partial_or_unpublished_proof_cannot_be_carried(self):
        proof,state=self.proof();proof['passed']=False
        self.assertIsNone(carried_scene_return(proof,state))
        proof,state=self.proof();proof['publication']['sha256']='wrong'
        self.assertIsNone(carried_scene_return(proof,state))
        proof,state=self.proof();proof['construction_return']['graphics']['started']=721
        self.assertIsNone(carried_scene_return(proof,state))
        proof,state=self.proof();proof['after']['commands_dirty']=1
        self.assertIsNone(carried_scene_return(proof,state))



if __name__=='__main__':unittest.main()
