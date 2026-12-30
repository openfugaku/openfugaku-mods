"""Focused native captures of key/action chrome on editors and popup windows."""
from fujimod.walkthroughs import ref, walkthrough
from .hero import _published_snapshot, _session_counter_snapshot, _wait_focalized_ui_page


@walkthrough('View the interval editor key actions', role='test')
def interval(camera, guide):
    camera.open_menu_item(ref(menu='ui_shooting_menu_node', key=0x8e))
    with guide.step('View INTERVAL/NUMBER OF TIMES'):
        assert _published_snapshot(camera).editor_open
    camera.press('back', navigation=True)


@walkthrough('View the Fn assignment popup key actions', role='test')
def popup(camera, guide):
    def presented(page):
        assert camera.word('session_error') == 0, hex(camera.word('session_error'))
        counters = _session_counter_snapshot(camera)
        return (counters['requested'] == counters['laid_out']
                == counters['presented']
                and not camera.word('FM_FocalHost_animationRunning'))

    camera.open_menu_item(ref(menu='ui_qfn_fn_buttons_node'))
    _wait_focalized_ui_page(camera, 'the presented Fn page', presented)
    with guide.step('View FUNCTION (Fn) SETTING'):
        assert _published_snapshot(camera).text(_published_snapshot(camera).title) == 'FUNCTION (Fn) SETTING'
    camera.select_menu_item(ref(menu='ui_qfn_fn_buttons_node', key=0))
    camera.press('ok', navigation=True)
    _wait_focalized_ui_page(camera, 'the presented Fn assignment popup',
                      lambda page: page.popup_open and presented(page))
    with guide.step('View Fn1 BUTTON SETTING'):
        assert _published_snapshot(camera).popup_open
    camera.press('back', navigation=True)
    with guide.step('Return to FUNCTION (Fn) SETTING'):
        assert not _published_snapshot(camera).popup_open
