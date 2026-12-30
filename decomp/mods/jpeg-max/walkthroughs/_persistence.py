"""Observe the framework's guest-written IMAGE QUALITY preference."""
from tools.walkthroughs import saved_settings


def saved_quality(camera,value_name):
    """Whether the card holds `value_name`, '' for a stock quality. A card that never held an
    added quality has no row, or no file, for a stock one."""
    document=saved_settings.saved(camera)
    if not isinstance(document,dict):
        return document is None and not value_name
    rows=document.get('stock_choices',{}).get('current',{}).get('values',[])
    quality=next((row for row in rows if row.get('setting')=='image_quality'),None)
    return (quality or {}).get('value','')==value_name
