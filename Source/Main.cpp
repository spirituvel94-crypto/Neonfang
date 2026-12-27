#include <JuceHeader.h>
using namespace juce;
struct Def { const char* name; float lo, hi, def; const char* ch; };
constexpr int NP=46;
static const Def D[NP]={
{"QUANTIZE",0,0,1,"1/16|1/8|1/4|1/2|1 Bar"},{"DIRECTION",0,0,0,"Forward|Backward|PingPong"},{"SLICE",0,0,2,"1/32|1/16|1/8|1/4|1/2|1 Bar"},{"SYNC",0,0,0,"Sync|Free"},
{"FREE ms",10,1000,120,0},{"NUDGE %",-50,50,0,0},{"FADE ms",0.5f,50,4,0},{"ENGINE",0,0,0,"Repitch|Grain"},
{"SPEED QTZ",0,0,1,"Off|Semitones|Octaves"},{"SNAP PUCK",0,0,0,"Off|On"},{"GLIDE ms",0,500,9,0},{"PITCH TRIM",-12,12,0,0},
{"QUALITY",0,0,0,"Clean|Vintage|Crushed"},{"SLOPE",0,0,0,"12 dB|24 dB"},{"FILTER RES",0,100,15,0},{"Y FADES LVL",0,0,0,"Off|On"},
{"X MIN",0.1f,1,0.25f,0},{"X CENTRE",0.5f,2,1,0},{"X MAX",1,8,4,0},{"X MODE",0,0,0,"Unipolar|Bipolar"},
{"X CURVE",0.2f,3,0.6f,0},{"Y AXIS",0,0,0,"Filter|Volume|Gate"},{"ON RELEASE",0,0,0,"Momentary|Latch"},{"RETURN ms",0,2000,0,0},
{"RETURN CURVE",0,0,1,"Linear|Exp"},{"DETENTS",0,0,1,"Off|On"},{"MIX %",0,100,100,0},{"AUTO DRY",0,0,1,"Off|On"},
{"OUTPUT dB",-24,12,0,0},{"RATCHET",0,0,0,"Off|On"},{"DIVISION",0,0,1,"1/8|1/16|1/32|1/64"},{"REPEATS",1,32,12,0},
{"RATE",0.25f,4,1,0},{"GATE %",5,100,100,0},{"JITTER %",0,100,0,0},{"LFO DEPTH",0,100,0,0},
{"LFO RATE",0,0,2,"1 Bar|1/2|1/4|1/8|1/16"},{"GATE SEQ",0,0,0,"Off|Trance|Offbeat|Gallop|Broken|Machine"},{"PASS PITCH",-12,12,0,0},{"ENV ATK ms",0,100,0,0},
{"ENV DECAY %",0,100,0,0},{"FEEDBACK %",0,90,0,0},{"PHASER %",0,100,0,0},{"PHASE RATE",0.05f,8,0.5f,0},
{"FLANGER %",0,100,0,0},{"FLANGE RATE",0.05f,8,0.3f,0}};
struct Pre { const char* name; const char* set; };
static const Pre PRE[12]={
{"Clean Slate",""},{"Breakneck Ratchet","29 1 30 2 31 12 32 1.6 33 74 34 50 1 1"},{"Tape Devil","23 600 10 250 12 1"},
{"Forest Gate","37 1 41 45 43 30"},{"Offbeat Acid","37 2 14 75 13 1 42 60"},{"Gallop Phase","37 3 42 85 43 2"},
{"Metal Flanger","44 90 45 0.15 41 40"},{"Falling Stairs","38 -2 2 1 22 1"},{"Grain Alien","7 1 35 60 36 4 40 30"},
{"Broken Machine","37 5 29 1 30 3 34 90 12 2"},{"Reverse Ritual","1 1 2 3 41 55 40 40"},{"Total Meltdown","37 4 29 1 30 3 35 80 36 3 42 70 44 60 41 60"}};
class Fang : public AudioProcessor {
public:
  AudioProcessorValueTreeState state;
  std::atomic<float> px{0.5f}, py{0.5f}, speedNow{1};
  std::atomic<bool> held{false}, forced{false}, rev{false}, rec{false}, play{false}, midiOn{false};
  AudioBuffer<float> ring, out, echo; int w=0, ow=0, ew=0, preset=0; std::atomic<int> gLen{0}, gPos{0}, len{4410};
  static AudioProcessorValueTreeState::ParameterLayout layout() {
    AudioProcessorValueTreeState::ParameterLayout l;
    for (int i=0;i<NP;++i) { auto& d=D[i]; ParameterID id{"p"+String(i),1};
      if (d.ch) l.add(std::make_unique<AudioParameterChoice>(id,d.name,StringArray::fromTokens(String(d.ch),"|",""),(int)d.def));
      else l.add(std::make_unique<AudioParameterFloat>(id,d.name,d.lo,d.hi,d.def)); }
    return l;
  }
  Fang() : AudioProcessor(BusesProperties().withInput("In",AudioChannelSet::stereo(),true).withOutput("Out",AudioChannelSet::stereo(),true)), state(*this,nullptr,"S",layout()) {}
  float get(int i) { return *state.getRawParameterValue("p"+String(i)); }
  void set(int i,float v) { auto* q=state.getParameter("p"+String(i)); q->setValueNotifyingHost(q->convertTo0to1(v)); }
  void load(int n) {
    preset=(n+12)%12; for (int i=0;i<NP;++i) set(i,D[i].def);
    auto t=StringArray::fromTokens(String(PRE[preset].set)," ","");
    for (int i=0;i+1<t.size();i+=2) set(t[i].getIntValue(),t[i+1].getFloatValue());
  }
  void clearGesture() { rec=false; play=false; gLen=0; gPos=0; }
  void prepareToPlay(double s,int block) override {
    sr=s; ring.setSize(2,(int)(s*12)); ring.clear(); out.setSize(2,(int)(s*16)); out.clear(); echo.setSize(2,(int)(s*4)); echo.clear(); w=ow=ew=0; active=false;
    dsp::ProcessSpec spec{s,(uint32)block,2}; phaser.prepare(spec); flanger.prepare(spec);
  }
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& l) const override { return l.getMainInputChannelSet()==AudioChannelSet::stereo() && l.getMainOutputChannelSet()==AudioChannelSet::stereo(); }
  float speedFor(float x,const float* v) {
    float d=(x-0.5f)*2, a=std::pow(std::abs(d),v[20]), s;
    if (d>=0) s=v[17]+(v[18]-v[17])*a; else s=v[17]+((v[19]>0.5f ? -v[18] : v[16])-v[17])*a;
    float step=v[8]<0.5f ? 0.0f : (v[8]<1.5f ? 1.0f : 12.0f);
    if (step>0 && std::abs(s)>0.05f) s=std::copysign(std::pow(2.0f,std::round(12*std::log2(std::abs(s))/step)*step/12),s);
    if (v[25]>0.5f && std::abs(s-1)<0.04f) s=1;
    return s;
  }
  float read(int c,double pos) {
    int n=ring.getNumSamples(); pos=std::fmod(pos,(double)n); if (pos<0) pos+=n;
    int i=(int)pos; float f=(float)(pos-i);
    return ring.getSample(c,i)*(1-f)+ring.getSample(c,(i+1)%n)*f;
  }
  void processBlock(AudioBuffer<float>& b,MidiBuffer& midi) override {
    ScopedNoDenormals nd;
    for (const auto m:midi) { auto msg=m.getMessage(); if (msg.isNoteOn()) midiOn=true; else if (msg.isNoteOff()) midiOn=false; }
    float v[NP]; for (int i=0;i<NP;++i) v[i]=get(i);
    double bpm=145, host=-1;
    if (auto* h=getPlayHead()) if (auto p=h->getPosition()) { if (auto x=p->getBpm()) bpm=*x; if (p->getIsPlaying()) if (auto q=p->getPpqPosition()) host=*q; }
    if (host>=0) beat=host;
    int n=b.getNumSamples(); double spb=sr*60/bpm;
    for (tick+=n; tick>=sr*0.01; tick-=sr*0.01) {
      if (rec && gLen<6000) { gx[gLen]=px; gy[gLen]=py; ++gLen; }
      else if (play && gLen>0) { gPos=(gPos+1)%gLen.load(); px=gx[gPos]; py=gy[gPos]; }
      if (!held && !play && v[22]<0.5f) {
        float k=v[23]<10 ? 1.0f : 10/v[23];
        for (auto* a:{&px,&py}) { float c=*a; *a = v[24]>0.5f ? c+(0.5f-c)*jmin(1.0f,k*4) : c+jlimit(-k/2,k/2,0.5f-c); }
      }
    }
    static const double Q[5]={0.25,0.5,1,2,4}, SL[6]={0.125,0.25,0.5,1,2,4}, DV[4]={0.5,0.25,0.125,0.0625}, LR[5]={4,2,1,0.5,0.25};
    static const int PAT[6]={0xffff,0xdddd,0x4444,0xbbbb,0x96a5,0xeb6d};
    bool want=held||forced||midiOn||play;
    float x=px, y=py, target=speedFor(x,v), glide=1-std::exp(-1.0f/(float)(sr*(0.001f+v[10]*0.001f)));
    int base=(int)(v[3]<0.5f ? SL[(int)v[2]]*spb : v[4]*0.001*sr);
    base=jlimit(64,ring.getNumSamples()/2,base);
    float cut=v[21]<0.5f ? (y<0.5f ? 20000*std::pow(0.005f,(0.5f-y)*2) : 20*std::pow(400.0f,(y-0.5f)*2)) : 20000;
    bool high=v[21]<0.5f && y>0.5f;
    float g=std::tan(MathConstants<float>::pi*jlimit(20.0f,(float)sr*0.45f,cut)/(float)sr), k=2-1.9f*v[14]*0.01f, a1=1/(1+g*(g+k)), a2=g*a1, a3=g*a2;
    float gain=Decibels::decibelsToGain(v[28]);
    for (int i=0;i<n;++i) {
      double now=beat+i/spb;
      bool grid=std::floor(now/Q[(int)v[0]])!=std::floor((now-1/spb)/Q[(int)v[0]]);
      if (want && !active && grid) { active=true; L=base; anchor=w-L+(int)(v[5]*0.01f*L); t=0; phase=0; pass=0; count=0; }
      if (!want) active=false;
      float in[2]={b.getSample(0,i),b.getSample(1,i)}, s[2];
      speed+=glide*(target-speed);
      if (!active) { for (int c=0;c<2;++c) { ring.setSample(c,w,in[c]); s[c]=v[27]>0.5f ? in[c] : 0; } w=(w+1)%ring.getNumSamples(); }
      else {
        bool rat=v[29]>0.5f;
        int cur=rat ? jmax(64,(int)(DV[(int)v[30]]*spb)) : L;
        float lfo=(float)std::sin(MathConstants<double>::twoPi*now/LR[(int)v[36]]);
        float sp=speed*std::pow(2.0f,(v[11]+v[38]*pass+lfo*v[35]*0.12f)/12);
        if (rat) sp*=std::pow(v[32],(float)(count%jmax(1,(int)v[31]))/jmax(1.0f,v[31]-1));
        sp=jlimit(-16.0f,16.0f,sp); speedNow=sp;
        bool grain=v[7]>0.5f;
        double ph=std::fmod(phase,(double)cur); if (ph<0) ph+=cur;
        bool back=(v[1]>0.5f && (v[1]<1.5f || pass%2==1)) != rev.load();
        double pos=anchor+(back ? cur-1-ph : ph);
        double fade=jmin(cur*0.5,v[6]*0.001*sr);
        float env=(float)jmin(1.0,ph/fade,(cur*v[33]*0.01-ph)/fade);
        double et=t/(double)cur;
        if (v[39]>0) env*=(float)jmin(1.0,t/(v[39]*0.001*sr));
        env=jmax(0.0f,env)*(float)std::exp(-et*v[40]*0.05);
        for (int c=0;c<2;++c) {
          if (grain) { float sum=0; double gl=sr*0.05;
            for (int j=0;j<2;++j) { double q=std::fmod(t/gl+j*0.5,1.0); sum+=read(c,pos+(q-0.5)*gl*(sp-1))*(float)std::pow(std::sin(MathConstants<double>::pi*q),2.0); }
            s[c]=sum*env; }
          else s[c]=read(c,pos)*env;
        }
        phase+=grain ? 1.0 : (double)sp; ++t;
        if (phase>=cur || phase<0) { phase-=std::floor(phase/cur)*cur; ++pass; ++count;
          if (rat && rng.nextFloat()<v[34]*0.01f) anchor+=(rng.nextInt(8)-4)*(cur/2); }
        for (int c=0;c<2;++c) s[c]=s[c]*v[26]*0.01f+in[c]*(1-v[26]*0.01f);
      }
      int step=(int)std::floor(now*4)&15; double fr=now*4-std::floor(now*4);
      bool open=(PAT[(int)v[37]]>>(15-step))&1;
      float gt=(v[37]<0.5f) ? 1.0f : (open && fr<0.8 ? 1.0f : 0.0f);
      if (v[21]>1.5f && std::fmod(now*8,1.0)>y) gt=0;
      gsm+=0.02f*(gt-gsm);
      float amp=gsm*(v[21]>0.5f && v[21]<1.5f ? jmin(1.0f,y*2) : 1.0f)*(v[15]>0.5f ? 1-std::abs(y-0.5f) : 1.0f);
      for (int c=0;c<2;++c) {
        float z=s[c];
        if (v[12]>0.5f) { float q=v[12]>1.5f ? 24.0f : 512.0f; z=std::round(z*q)/q; }
        for (int f=0;f<(v[13]>0.5f ? 2 : 1);++f) {
          float& i1=z1[c][f]; float& i2=z2[c][f];
          float v3=z-i2, bp=a1*i1+a2*v3, lp=i2+a2*i1+a3*v3; i1=2*bp-i1; i2=2*lp-i2;
          z=high ? z-k*bp-lp : lp;
        }
        int d=jlimit(1,echo.getNumSamples()-1,base);
        float old=echo.getSample(c,(ew-d+echo.getNumSamples())%echo.getNumSamples());
        z+=old*v[41]*0.01f;
        echo.setSample(c,ew,std::tanh(z));
        b.setSample(c,i,z*amp);
      }
      ew=(ew+1)%echo.getNumSamples();
    }
    beat+=n/spb;
    dsp::AudioBlock<float> blk(b); dsp::ProcessContextReplacing<float> ctx(blk);
    phaser.setRate(v[43]); phaser.setDepth(0.9f); phaser.setFeedback(0.7f); phaser.setCentreFrequency(900); phaser.setMix(v[42]*0.005f); phaser.process(ctx);
    flanger.setRate(v[45]); flanger.setDepth(0.3f); flanger.setCentreDelay(2); flanger.setFeedback(0.8f); flanger.setMix(v[44]*0.005f); flanger.process(ctx);
    for (int i=0;i<n;++i) { for (int c=0;c<2;++c) { float z=std::tanh(b.getSample(c,i)*gain); b.setSample(c,i,z); out.setSample(c,ow,z); } ow=(ow+1)%out.getNumSamples(); }
    lastBpm=bpm;
  }
  void resample(File f) {
    int size=out.getNumSamples(), n=jmin(size,(int)(sr*960/lastBpm));
    AudioBuffer<float> copy(2,n); for (int c=0;c<2;++c) for (int i=0;i<n;++i) copy.setSample(c,i,out.getSample(c,(ow-n+i+size)%size));
    f=f.withFileExtension("wav"); f.deleteFile(); auto st=f.createOutputStream(); if (!st) return;
    WavAudioFormat wav; std::unique_ptr<AudioFormatWriter> wr(wav.createWriterFor(st.get(),sr,2,24,{},0));
    if (wr) { st.release(); wr->writeFromAudioSampleBuffer(copy,0,n); }
  }
  const String getName() const override { return "Neonfang"; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  double getTailLengthSeconds() const override { return 2; }
  int getNumPrograms() override { return 12; }
  int getCurrentProgram() override { return preset; }
  void setCurrentProgram(int i) override { if (i!=preset) load(i); }
  const String getProgramName(int i) override { return PRE[i].name; }
  void changeProgramName(int,const String&) override {}
  bool hasEditor() const override { return true; }
  AudioProcessorEditor* createEditor() override;
  void getStateInformation(MemoryBlock& m) override { if (auto x=state.copyState().createXml()) copyXmlToBinary(*x,m); }
  void setStateInformation(const void* d,int s) override { if (auto x=getXmlFromBinary(d,s)) state.replaceState(ValueTree::fromXml(*x)); }
private:
  double sr=44100, beat=0, phase=0, tick=0, lastBpm=145; bool active=false; int L=4410, anchor=0, pass=0, count=0; int64 t=0;
  float speed=1, gsm=1, z1[2][2]={}, z2[2][2]={}, gx[6000]={}, gy[6000]={}; Random rng;
  dsp::Phaser<float> phaser; dsp::Chorus<float> flanger;
};
static const Colour lime(0xffc8ff00), pink(0xffff1fb4), cyan(0xff00f0ff);
struct Look : LookAndFeel_V4 {
  Look() { setColour(ComboBox::backgroundColourId,Colours::black); setColour(ComboBox::outlineColourId,pink); setColour(ComboBox::textColourId,lime);
    setColour(TextButton::buttonColourId,Colours::black); setColour(TextButton::buttonOnColourId,pink); setColour(TextButton::textColourOffId,cyan);
    setColour(Slider::textBoxTextColourId,Colours::white); setColour(PopupMenu::backgroundColourId,Colours::black); }
  void drawLinearSlider(Graphics& g,int x,int y,int w,int h,float pos,float,float,Slider::SliderStyle,Slider&) override {
    g.setColour(cyan.withAlpha(0.12f)); g.fillRoundedRectangle((float)x,(float)y,(float)w,(float)h,h*0.5f);
    g.setColour(cyan.withAlpha(0.45f)); g.fillRoundedRectangle((float)x,(float)y,jmax(4.0f,pos-x),(float)h,h*0.5f);
    g.setColour(lime); g.fillRect(pos-2,(float)y,3.0f,(float)h);
  }
};
class Editor : public AudioProcessorEditor, private Timer {
  Fang& p; Look look; Slider sl[NP]; ComboBox cb[NP], pb;
  std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment> sa[NP];
  std::unique_ptr<AudioProcessorValueTreeState::ComboBoxAttachment> ca[NP];
  TextButton bt[13]; ValueTree A,B; std::unique_ptr<FileChooser> fc;
  const Rectangle<float> pad{420,130,340,340};
  Component& ctl(int i) { return D[i].ch ? (Component&)cb[i] : (Component&)sl[i]; }
public:
  Editor(Fang& f):AudioProcessorEditor(f),p(f) {
    setLookAndFeel(&look);
    for (int i=0;i<NP;++i) { auto id="p"+String(i);
      if (D[i].ch) { cb[i].addItemList(StringArray::fromTokens(String(D[i].ch),"|",""),1); ca[i]=std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment>(p.state,id,cb[i]); }
      else { sl[i].setSliderStyle(Slider::LinearBar); sa[i]=std::make_unique<AudioProcessorValueTreeState::SliderAttachment>(p.state,id,sl[i]); sl[i].setNumDecimalPlacesToDisplay(2); }
      addAndMakeVisible(ctl(i)); }
    const char* n[13]={"TRIGGER","REVERSE","REC","PLAY","CLEAR","HOME","A","B","A > B","SAVE","LOAD","RESAMPLE","NEXT >"};
    for (int i=0;i<13;++i) { bt[i].setButtonText(n[i]); addAndMakeVisible(bt[i]); }
    for (int i=0;i<12;++i) pb.addItem(PRE[i].name,i+1);
    pb.setSelectedId(p.preset+1,dontSendNotification); addAndMakeVisible(pb);
    pb.onChange=[this]{ p.load(pb.getSelectedId()-1); };
    bt[12].onClick=[this]{ pb.setSelectedId((p.preset+1)%12+1); };
    bt[0].onClick=[this]{ p.forced=!p.forced; }; bt[1].onClick=[this]{ p.rev=!p.rev; };
    bt[2].onClick=[this]{ if (!p.rec) p.clearGesture(); p.rec=!p.rec; };
    bt[3].onClick=[this]{ p.rec=false; p.play=!p.play; }; bt[4].onClick=[this]{ p.clearGesture(); };
    bt[5].onClick=[this]{ p.px=0.5f; p.py=0.5f; };
    A=p.state.copyState(); B=A.createCopy();
    bt[6].onClick=[this]{ swapTo(false); }; bt[7].onClick=[this]{ swapTo(true); };
    bt[8].onClick=[this]{ B=p.state.copyState(); };
    bt[9].onClick=[this]{ choose(true,"*.neonfang",[this](File f){ if (auto x=p.state.copyState().createXml()) x->writeTo(f.withFileExtension("neonfang")); }); };
    bt[10].onClick=[this]{ choose(false,"*.neonfang",[this](File f){ if (auto x=XmlDocument::parse(f)) p.state.replaceState(ValueTree::fromXml(*x)); }); };
    bt[11].onClick=[this]{ choose(true,"*.wav",[this](File f){ p.resample(f); }); };
    setSize(1180,710); startTimerHz(30);
  }
  ~Editor() override { setLookAndFeel(nullptr); }
  bool onB=false;
  void swapTo(bool b) { if (b==onB) return; (onB ? B : A)=p.state.copyState(); onB=b; p.state.replaceState((b ? B : A).createCopy()); }
  void choose(bool save,const char* pattern,std::function<void(File)> fn) {
    fc=std::make_unique<FileChooser>(save ? "Save" : "Load",File(),pattern);
    fc->launchAsync(save ? FileBrowserComponent::saveMode : FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,[fn](const FileChooser& c){ if (c.getResult()!=File()) fn(c.getResult()); });
  }
  void resized() override {
    pb.setBounds(300,10,260,30); bt[12].setBounds(566,10,70,30);
    for (int i=9;i<12;++i) bt[i].setBounds(660+(i-9)*100,10,94,30);
    for (int i=0;i<9;++i) bt[i].setBounds(20+i*128,662,118,36);
    for (int i=0;i<32;++i) ctl(i).setBounds((i<16 ? 120 : 1010),54+(i%16)*31,154,24);
    for (int i=32;i<NP;++i) ctl(i).setBounds(16+((i-32)%7)*166,570+((i-32)/7)*46,150,24);
  }
  void mouseDown(const MouseEvent& e) override { if (pad.expanded(10).contains(e.position)) { p.held=true; mouseDrag(e); } }
  void mouseDrag(const MouseEvent& e) override {
    if (!p.held) return;
    float x=jlimit(0.0f,1.0f,(e.position.x-pad.getX())/pad.getWidth()), y=jlimit(0.0f,1.0f,(pad.getBottom()-e.position.y)/pad.getHeight());
    if (p.get(9)>0.5f) x=std::round(x*24)/24;
    p.px=x; p.py=y;
  }
  void mouseUp(const MouseEvent&) override { p.held=false; }
  void timerCallback() override {
    bool on[5]={p.forced.load(),p.rev.load(),p.rec.load(),p.play.load(),false};
    for (int i=0;i<4;++i) bt[i].setToggleState(on[i],dontSendNotification);
    bt[6].setToggleState(!onB,dontSendNotification); bt[7].setToggleState(onB,dontSendNotification);
    repaint();
  }
  void paint(Graphics& g) override {
    g.fillAll(Colour(0xff030305));
    g.setColour(lime); g.setFont(Font(FontOptions(30.0f,Font::bold))); g.drawText("NEONFANG",16,8,260,34,Justification::left);
    float cx=590, cy=300; int n=p.ring.getNumSamples();
    if (n>0) for (int i=0;i<240;++i) {
      float a=i*MathConstants<float>::twoPi/240;
      int at=(p.w+(int)((int64)i*n/240))%n;
      float m=jmin(1.0f,p.ring.getMagnitude(at,jmin(n/240,n-at)));
      g.setColour((i%8<4 ? pink : cyan).withAlpha(0.9f));
      g.drawLine(cx+std::sin(a)*198,cy-std::cos(a)*198,cx+std::sin(a)*(202+m*48),cy-std::cos(a)*(202+m*48),3);
    }
    g.setColour(lime.withAlpha(0.25f));
    for (int r=1;r<=6;++r) g.drawEllipse(cx-r*32.0f,cy-r*32.0f,r*64.0f,r*64.0f,1);
    g.drawLine(cx-192,cy,cx+192,cy,1); g.drawLine(cx,cy-192,cx,cy+192,1);
    float x=pad.getX()+p.px*pad.getWidth(), y=pad.getBottom()-p.py*pad.getHeight();
    g.setColour(pink.withAlpha(0.3f)); g.fillEllipse(x-24,y-24,48,48); g.drawLine(cx,cy,x,y,2);
    g.setColour(lime); g.fillEllipse(x-9,y-9,18,18);
    g.setFont(22.0f); g.drawText(String(p.speedNow.load(),2)+"x",490,520,200,30,Justification::centred);
    g.setColour(cyan); g.setFont(11.0f);
    for (int i=0;i<32;++i) g.drawText(D[i].name,(i<16 ? 16 : 906),54+(i%16)*31,100,24,Justification::right);
    for (int i=32;i<NP;++i) { auto r=ctl(i).getBounds(); g.drawText(D[i].name,r.getX(),r.getY()-14,150,13,Justification::left); }
  }
};
AudioProcessorEditor* Fang::createEditor() { return new Editor(*this); }
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new Fang(); }
