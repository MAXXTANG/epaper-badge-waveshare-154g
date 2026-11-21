#include "../firmware/XiaoWeatherClock/ClockCanvas.h"
#include <cassert>
#include <cstdio>
#include "../firmware/XiaoWeatherClock/ButtonInput.h"
#include "../firmware/XiaoWeatherClock/RefreshPolicy.h"

int main(int argc, char **argv) {
  ClockCanvas c;
  // A zero has no middle segment, an eight does. Check actual raster output.
  c.segments(10,10,"0",32,62,6);
  assert(c.at(25,41)==ClockCanvas::White);
  assert(c.at(25,12)==ClockCanvas::Black);
  c.clear();c.segments(10,10,"8",32,62,6);
  assert(c.at(25,41)==ClockCanvas::Black);
  c.clear();c.segments(10,10,"-",32,62,6);
  assert(c.at(25,41)==ClockCanvas::Black);
  assert(c.at(25,12)==ClockCanvas::White);
  // Offscreen geometry must be clipped without writing past the framebuffer.
  c.rect(-5,-8,12,15,ClockCanvas::Red);
  c.rect(195,195,20,20,ClockCanvas::Yellow);
  assert(c.at(0,0)==ClockCanvas::Red);
  assert(c.at(199,199)==ClockCanvas::Yellow);
  c.face("2026-10-31 Sat","21:35","25.6","88","JIAOXI / YILAN","WX 21:30 / 5 MIN",true,false);
  if(argc>1){
    FILE *f=fopen(argv[1],"wb");assert(f);fprintf(f,"P6\n200 200\n255\n");
    const unsigned char colors[4][3]={{15,20,17},{250,250,240},{240,192,18},{185,38,32}};
    for(int y=0;y<200;y++)for(int x=0;x<200;x++)fwrite(colors[c.at(x,y)],1,3,f);
    fclose(f);
  }
  // Missing weather has dashes; exercise longest supported negative reading.
  c.face("WAITING FOR TIME","--:--","--.-","--","JIAOXI / YILAN","WAITING FOR WEATHER",false,true);
  c.face("2026-10-31 Sat","23:59","-90.0","100","JIAOXI / YILAN","WX 21:30 / STALE",false,true);
  // Verify every pixel against its opposite coordinate, including all four
  // positions within a packed byte, then verify the involution exactly.
  ClockCanvas original=c;
  for(int y=0;y<200;++y)for(int x=0;x<200;++x)
    original.pixel(x,y,uint8_t((x+3*y+x/7+y/11)%4));
  c=original;c.rotate180();
  for(int y=0;y<200;++y)for(int x=0;x<200;++x)assert(c.at(x,y)==original.at(199-x,199-y));
  c.rotate180();assert(memcmp(c.pixels,original.pixels,ClockCanvas::Bytes)==0);
  ButtonInput button(2000);
  assert(button.update(true,100)==ButtonInput::None);
  assert(button.update(false,110)==ButtonInput::None); // bounce ignored
  assert(button.update(false,150)==ButtonInput::None);
  button.update(true,200);button.update(true,240);button.update(false,300);
  assert(button.update(false,340)==ButtonInput::ShortPress);
  button.update(true,400);button.update(true,440);
  assert(button.update(true,2440)==ButtonInput::LongPress);
  assert(button.update(true,2500)==ButtonInput::None);
  button.update(false,2600);assert(button.update(false,2640)==ButtonInput::None);
  // A physical flip is usable after a short gap, independently of weather's
  // three-minute limit. At four seconds it still waits; at five it is ready.
  assert(clock_refresh::rotationPending(true,true,false));
  assert(!clock_refresh::rotationPending(true,false,false));
  assert(!clock_refresh::rotationPending(false,true,false));
  assert(clock_refresh::waitMs(14000,10000,true,true)==1000);
  assert(clock_refresh::waitMs(15000,10000,true,true)==0);
  assert(clock_refresh::waitMs(15000,10000,true,false)==175000);
  assert(clock_refresh::waitMs(190000,10000,true,false)==0);
  assert(clock_refresh::waitMs(0x20,0xfffffff0,true,true)==4952);
  assert(clock_refresh::waitMs(0x20,0xfffffff0,true,false)==179952);
  puts("Manual flip timing, normal cooldown, cancelled flips and timer wrap passed.");
  puts("180-degree packed pixels, round trip, debounce and short/long separation passed.");
  puts("Clock canvas: segment raster, palette, clipping and extreme values passed.");
}
