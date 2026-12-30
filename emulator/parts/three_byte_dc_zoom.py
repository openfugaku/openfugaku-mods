"""Three-byte lens interface with a separately wired finite DC zoom axis.

XQ field29/2A in table8A4D00 select bank3/register0 bits7/6. PWM6 gates
the bridge; counter0 counts external motor edges and capture1 measures their
spacing. GPIO3.4 is the home vane. Relative travel, vane position, reset pose
and PWM-to-edge scale are unmeasured.
"""
from .lens_controllers import ThreeByteLensController
from ..hardware import UnsupportedDevice
from ..pulse_devices import PulseOutputs


class ThreeByteDCZoomLensController(ThreeByteLensController):
    MOTION_IRQS = {'focus':14,'iris':12}

    def _focus_home_level(self):
        return int(self.position['focus']<=-self.HOME_THRESHOLD)

    def __init__(self,board,*,capture_source,pwm_edge_scale=500,home_position=-128,travel_limits=(-8192,8192),**refs):
        super().__init__(board,**refs)
        if capture_source.board is not board or capture_source.pulses is not self.pulses:
            raise ValueError('DC zoom requires the attached pulse capture peer')
        if type(pwm_edge_scale) is not int or pwm_edge_scale<1:
            raise ValueError('DC zoom requires a positive explicit edge scale')
        if (type(travel_limits)is not tuple or len(travel_limits)!=2
                or any(type(v)is not int for v in travel_limits)
                or not -32768<travel_limits[0]<0<travel_limits[1]<32768):
            raise ValueError('DC zoom requires finite signed relative travel around its reset pose')
        if type(home_position)is not int or not travel_limits[0]<home_position<travel_limits[1]:
            raise ValueError('DC zoom home vane must lie inside the declared travel')
        self.capture=capture_source
        self.pwm_edge_scale=pwm_edge_scale
        self.home_position=home_position
        self.travel_limits=travel_limits
        self.zoom_position=0
        self.zoom_configuration=None
        self.zoom_due=None
        self.zoom_level=0
        self._zoom_sensor()

    def _zoom_sensor(self):
        level=int(self.zoom_position<=self.home_position)
        if self.gpio.gpio_input_pin(3,4)!=level:
            self.gpio.set_gpio_input_pin(3,4,level,source=type(self).__name__)

    def _zoom_configuration(self):
        drive=self.registers.get(0x30,0)>>6&3
        base=self.pulses.CHANNEL_BASE+6*0x100
        pwm=tuple(self.pulses.registers.get(base+offset,0)for offset in (0,8,12,16))
        enabled=drive in (1,2) and bool(self.pulses.enabled&1<<6)
        if enabled and (pwm[0] not in range(0x8800,0x8804)or pwm[1]<2 or pwm[2]!=pwm[1]-1 or not 0<pwm[3]<=pwm[1]):
            raise UnsupportedDevice('DC zoom requires a complete PWM clock')
        return drive,pwm,enabled

    def _zoom_period(self,configuration):
        _,pwm,_=configuration
        return max(1,(pwm[1]*(1,8,32,128)[pwm[0]&3]*self.pwm_edge_scale+pwm[3]-1)//pwm[3])

    def next_event_tick(self,now):
        dates=[super().next_event_tick(now),self.zoom_due]
        if self._zoom_configuration()!=self.zoom_configuration:dates.append(now)
        return min((d for d in dates if d is not None),default=None)

    def tick(self,board):
        changed=super().tick(board)
        now=board.virtual_ticks
        while self.zoom_due is not None and now>=self.zoom_due:
            edge=self.zoom_due
            direction=1 if self.zoom_configuration[0]==1 else -1
            position=self.zoom_position+direction
            if self.travel_limits[0]<=position<=self.travel_limits[1]:
                self.zoom_position=position
                self._zoom_sensor()
                if self.pulses.enabled&1:
                    self.pulses.add_counter_edges(0,1,source=PulseOutputs.COUNTER_LENS_PROFILE)
                self.zoom_level^=1
                self.capture.input_level(self.zoom_level)
                self.zoom_due+=self._zoom_period(self.zoom_configuration)
            else:self.zoom_due=None
            changed=True
        configuration=self._zoom_configuration()
        if configuration!=self.zoom_configuration:
            self.zoom_configuration=configuration
            self.zoom_due=now+self._zoom_period(configuration)if configuration[-1]else None
            changed=True
        return changed

    def transmit(self,core,word):
        self.tick(self.board)
        super().transmit(core,word)
        self.tick(self.board)

    def snapshot(self):
        return dict(super().snapshot(),zoom_position=self.zoom_position,zoom_due=self.zoom_due,
            zoom_configuration=self.zoom_configuration,zoom_level=self.zoom_level,pwm_edge_scale=self.pwm_edge_scale,
            home_position=self.home_position,travel_limits=self.travel_limits,
            zoom_limits='Finite declared relative travel, reset0; home vane GPIO3.4 at declared position; PWM/edge scale unmeasured; no firmware callbacks or mechanical calibration')
