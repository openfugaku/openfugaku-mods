"""Stock-feature walkthrough cameras for X-Processor 5 bodies booted from the catalog.

`Xp5Camera` holds what every such body shares: the guest clock, newest-frame capture,
physical key and position inputs through the board's key and position models, and the
firmware's own key scanner as the acceptance observation (valid under any execution
policy, including the hypervisor's interactive one). A body binds it with facts only, in
its walkthrough catalog (`implementations.camera`).
"""
