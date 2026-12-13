using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Windows.Forms;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Collections.Generic;
using System.Linq;
class TacticalButton:Button {
 public bool Selected,Primary=false;
 public Color Accent=Color.FromArgb(148,211,200);
 bool hover;
 public int NavIndex=-1;
 public bool RoundPlay,AudioIcon,Muted,BookStyle;
 public float Pulse,Reveal=1f;
 public void ShapeCircle(){using(var path=new GraphicsPath()){path.AddEllipse(0,0,Width,Height);var old=Region;Region=new Region(path);if(old!=null)old.Dispose();}}

 float hoverAmount,activeAmount;
 public bool AnimateNav(){
  if(NavIndex<0)return false;
  float h=hover?1f:0f,a=Selected?1f:0f;
  if(Math.Abs(h-hoverAmount)<.012f&&Math.Abs(a-activeAmount)<.012f)return false;
  hoverAmount+=(h-hoverAmount)*.16f;activeAmount+=(a-activeAmount)*.18f;Invalidate();return true;
 }
 static Color Mix(Color a,Color b,float t){t=Math.Max(0,Math.Min(1,t));return Color.FromArgb((int)(a.R+(b.R-a.R)*t),(int)(a.G+(b.G-a.G)*t),(int)(a.B+(b.B-a.B)*t));}
 void NavIcon(Graphics g,int id,float x,float y,float z,Color c){
  var state=g.Save();g.TranslateTransform(x,y);g.ScaleTransform(z,z);
  using(var p=new Pen(c,1.35f)){p.StartCap=LineCap.Round;p.EndCap=LineCap.Round;p.LineJoin=LineJoin.Round;
   switch(id){
   case 0:g.DrawLines(p,new[]{new PointF(1,8),new PointF(9,1),new PointF(17,8)});g.DrawLines(p,new[]{new PointF(3,7),new PointF(3,17),new PointF(7,17),new PointF(7,11),new PointF(11,11),new PointF(11,17),new PointF(15,17),new PointF(15,7)});break;
   case 1:for(int i=0;i<3;i++){float yy=3+i*6,xx=i==1?12:6;g.DrawLine(p,1,yy,17,yy);using(var b=new SolidBrush(Color.FromArgb(14,24,29)))g.FillEllipse(b,xx-2,yy-2,4,4);g.DrawEllipse(p,xx-2,yy-2,4,4);}break;
   case 2:g.DrawLines(p,new[]{new PointF(1,4),new PointF(7,4),new PointF(9,6),new PointF(17,6),new PointF(17,16),new PointF(1,16),new PointF(1,4)});g.DrawLine(p,3,9,15,9);break;
   case 3:g.DrawEllipse(p,1,1,16,16);g.DrawEllipse(p,5,1,8,16);g.DrawLine(p,2,9,16,9);break;
   case 4:g.DrawEllipse(p,1,1,16,16);g.DrawLine(p,9,8,9,13);g.DrawLine(p,9,5,9,5.5f);break;
   case 5:g.DrawLines(p,new[]{new PointF(8,2),new PointF(2,2),new PointF(2,16),new PointF(8,16)});g.DrawLine(p,6,9,17,9);g.DrawLines(p,new[]{new PointF(13,5),new PointF(17,9),new PointF(13,13)});break;
   case 6:g.DrawLine(p,2,9,17,9);g.DrawLines(p,new[]{new PointF(7,4),new PointF(2,9),new PointF(7,14)});break;
   case 7:g.DrawPolygon(p,new[]{new PointF(1,6),new PointF(5,6),new PointF(10,2),new PointF(10,16),new PointF(5,12),new PointF(1,12)});g.DrawArc(p,7,4,8,10,-65,130);break;
   case 8:g.DrawLines(p,new[]{new PointF(1,12),new PointF(5,12),new PointF(8,4),new PointF(11,15),new PointF(14,8),new PointF(17,8)});break;
   case 9:g.DrawPolygon(p,new[]{new PointF(3,1),new PointF(12,1),new PointF(15,4),new PointF(15,17),new PointF(3,17)});g.DrawLine(p,6,1,6,5);g.DrawLine(p,9,1,9,5);g.DrawRectangle(p,6,10,6,4);break;  // cartão de memória (SAVES)
   }
  }g.Restore(state);
 }
 void PaintNav(Graphics g){
  float z=Height/43f;float f=activeAmount,h=hoverAmount;
  var r=new Rectangle(0,0,Width,Height);
  Color baseColor=Color.FromArgb(13,22,27);
  float strength=Math.Max(f,h*.65f);
  g.Clear(baseColor);
  if(strength>.01f){
   using(var path=new GraphicsPath()){
    path.AddPolygon(new[]{new PointF(0,4*z),new PointF(Width-13*z,4*z),new PointF(Width-2*z,15*z),new PointF(Width-2*z,Height-4*z),new PointF(0,Height-4*z)});
    using(var br=new LinearGradientBrush(r,Color.FromArgb((int)(strength*175),36,86,86),Color.FromArgb((int)(strength*50),25,49,55),0f))g.FillPath(br,path);
    using(var pen=new Pen(Color.FromArgb((int)(strength*110),119,206,193)))g.DrawPath(pen,path);
   }
   using(var pen=new Pen(Color.FromArgb((int)(strength*205),Accent),1.4f*z))g.DrawLine(pen,5*z,7*z,32*z,7*z);
  }
  Color c=Mix(Color.FromArgb(147,167,170),Color.FromArgb(230,247,242),Math.Max(f,h*.8f));
  Color icon=Mix(Color.FromArgb(105,140,145),Accent,Math.Max(f,h));
  float dx=4*z*Math.Max(h,f);
  NavIcon(g,NavIndex,12*z+dx,12*z,z,icon);
  string label=Text;
  using(var ft=new Font("Segoe UI Semibold",14*z,FontStyle.Regular,GraphicsUnit.Pixel))
  using(var br=new SolidBrush(c))using(var fmt=new StringFormat{LineAlignment=StringAlignment.Center,Trimming=StringTrimming.EllipsisCharacter,FormatFlags=StringFormatFlags.NoWrap})g.DrawString(label,ft,br,new RectangleF(42*z+dx,0,Width-67*z,Height),fmt);

  if(f>.02f)using(var p=new Pen(Color.FromArgb((int)(f*230),Accent),1.4f*z))g.DrawLines(p,new[]{new PointF(Width-19*z,17*z),new PointF(Width-14*z,21*z),new PointF(Width-19*z,25*z)});
  if(Reveal<.99f)using(var b=new SolidBrush(Color.FromArgb((int)((1-Reveal)*240),15,24,29)))g.FillRectangle(b,r);
  if(Focused&&ShowFocusCues)ControlPaint.DrawFocusRectangle(g,Rectangle.Inflate(r,-3,-3),c,baseColor);
 }
 public TacticalButton(){FlatStyle=FlatStyle.Flat;FlatAppearance.BorderSize=0;Cursor=Cursors.Hand;TabStop=true;SetStyle(ControlStyles.UserPaint|ControlStyles.AllPaintingInWmPaint|ControlStyles.OptimizedDoubleBuffer,true);ForeColor=Color.White;}
 public static Action HoverSound;
 protected override void OnMouseDown(MouseEventArgs e){LauncherVisual.TraceS("down "+Text);base.OnMouseDown(e);}
 protected override void OnMouseUp(MouseEventArgs e){LauncherVisual.TraceS("up "+Text+" "+e.Location);base.OnMouseUp(e);}
 protected override void OnClick(EventArgs e){LauncherVisual.TraceS("click "+Text);base.OnClick(e);}
 protected override void OnMouseEnter(EventArgs e){hover=true;if(Enabled&&HoverSound!=null)HoverSound();Invalidate();base.OnMouseEnter(e);}
 protected override void OnMouseLeave(EventArgs e){hover=false;Invalidate();base.OnMouseLeave(e);}
 protected override void OnEnabledChanged(EventArgs e){Invalidate();base.OnEnabledChanged(e);}
 protected override void OnPaint(PaintEventArgs e){
  var g=e.Graphics;g.SmoothingMode=SmoothingMode.AntiAlias;g.TextRenderingHint=TextRenderingHint.ClearTypeGridFit;
  if(NavIndex>=0){PaintNav(g);return;}
  if(AudioIcon){
   g.Clear(Color.FromArgb(8,13,16));
   float z=Math.Min(Width,Height)/28f;NavIcon(g,7,Width/2f-9*z,Height/2f-9*z,z,Muted?Color.FromArgb(100,116,118):Accent);
   if(Muted)using(var p=new Pen(Color.FromArgb(225,120,109),1.6f*z))g.DrawLine(p,Width*.28f,Height*.76f,Width*.72f,Height*.24f);
   if(hover||Focused)using(var p=new Pen(Accent))g.DrawRectangle(p,1,1,Width-3,Height-3);
   return;
  }
  if(BookStyle){
   g.Clear(Color.FromArgb(16,28,33));
   float z=Height/36f,y=Height/2f;var bookColor=hover?Color.FromArgb(229,255,245):Accent;
   using(var pn=new Pen(bookColor,1.35f*z)){
    pn.LineJoin=LineJoin.Round;
    g.DrawLines(pn,new[]{new PointF(9*z,y-8*z),new PointF(17*z,y-6*z),new PointF(25*z,y-8*z),new PointF(25*z,y+7*z),new PointF(17*z,y+9*z),new PointF(9*z,y+7*z),new PointF(9*z,y-8*z)});
    g.DrawLine(pn,17*z,y-6*z,17*z,y+9*z);
    g.DrawLine(pn,8*z,Height-3,Width-10*z,Height-3);
    g.DrawLines(pn,new[]{new PointF(Width-16*z,y-3*z),new PointF(Width-12*z,y),new PointF(Width-16*z,y+3*z)});
   }
   TextRenderer.DrawText(g,Text,Font,new Rectangle((int)(31*z),0,Width-(int)(52*z),Height),bookColor,TextFormatFlags.VerticalCenter|TextFormatFlags.Left|TextFormatFlags.EndEllipsis);return;
  }
  if(RoundPlay){
   g.Clear(Color.FromArgb(14,23,28));
   float d=Math.Min(Width,Height)-4, cx=Width/2f,cy=Height/2f;
   var r0=new RectangleF(cx-d/2,cy-d/2,d,d);
   using(var b=new LinearGradientBrush(r0,Color.FromArgb(54,94,99),Color.FromArgb(22,42,49),65f))g.FillEllipse(b,r0);
   float pulse=.5f+.5f*(float)Math.Sin(Pulse);
   using(var p=new Pen(Color.FromArgb((int)(100+85*pulse),121,223,212),1.8f))g.DrawEllipse(p,r0);
   using(var p=new Pen(Color.FromArgb(55,166,224,217),1f))g.DrawEllipse(p,cx-d*.39f,cy-d*.39f,d*.78f,d*.78f);
   using(var p=new Pen(Color.FromArgb((int)(145+95*pulse),158,238,218),2.5f))g.DrawArc(p,r0,-90+Pulse*34,82);
   if(Enabled&&hover)using(var b=new SolidBrush(Color.FromArgb(35,160,241,220)))g.FillEllipse(b,r0);
   using(var b=new SolidBrush(Enabled?Color.FromArgb(225,255,247):Color.FromArgb(168,202,199)))g.FillPolygon(b,new[]{new PointF(cx-d*.11f,cy-d*.19f),new PointF(cx+d*.21f,cy),new PointF(cx-d*.11f,cy+d*.19f)});
   if(Focused&&ShowFocusCues)using(var p=new Pen(Accent))g.DrawEllipse(p,cx-d*.3f,cy-d*.3f,d*.6f,d*.6f);
   return;
  }
  var r=new Rectangle(0,0,Width-1,Height-1);
  Color fill=Primary?(Enabled?Color.FromArgb(140,209,194):Color.FromArgb(48,70,71)):Selected?Color.FromArgb(35,62,66):hover?Color.FromArgb(32,44,48):Color.FromArgb(17,27,31);
  using(var br=new SolidBrush(fill))g.FillRectangle(br,r);
  using(var pn=new Pen(Selected||Primary||hover?Accent:Color.FromArgb(53,70,73)))g.DrawRectangle(pn,r);
  if(Selected&&!Primary)using(var br=new SolidBrush(Accent))g.FillRectangle(br,0,0,3,Height);
  Color c=Primary?(Enabled?Color.FromArgb(10,24,25):Color.FromArgb(182,202,199)):Enabled?Color.FromArgb(222,233,229):Color.FromArgb(136,151,151);
  TextRenderer.DrawText(g,Text,Font,r,c,TextFormatFlags.HorizontalCenter|TextFormatFlags.VerticalCenter|TextFormatFlags.NoPadding|TextFormatFlags.EndEllipsis);
  if(Focused&&ShowFocusCues)ControlPaint.DrawFocusRectangle(g,Rectangle.Inflate(r,-4,-4),c,fill);
 }
}
class LauncherVisual:Form {
 const int W=1120,H=680;
 readonly Color bg=Color.FromArgb(10,15,19), muted=Color.FromArgb(140,161,165), teal=Color.FromArgb(153,218,205), white=Color.FromArgb(231,239,235), red=Color.FromArgb(191,76,67);
 readonly bool preview; Installed installation; string message; int section=0, backend=0; bool running=false; float k=1; Image cover;
 float navY=193; int[] navPositions={193,400,253,193,385,313};
 bool preferences=false,reduceMotion=false,sidebarTarget=false;int lastMain=0,sidebarPhase=0;float sidebarOffset=0;long lastPulse=0;
 Stopwatch sidebarTransition=Stopwatch.StartNew(),pulseClock=Stopwatch.StartNew();
 TacticalButton exitNav,backNav,renderNav,audioNav,motionNav,soundPref,motionPref,maxButton;
 TacticalButton[] gfx=new TacticalButton[10];
 string[] gfxLabels={"PRESET GR\u00c1FICO","RESOLU\u00c7\u00c3O INTERNA","MSAA","ANISOTR\u00d3PICO","QUADROS","JANELA DO JOGO","VSYNC","SHADERS ANTECIPADOS","TEXTURAS HD / CACHE","PROPOR\u00c7\u00c3O"};
 string[][] gfxOptions={
 new[]{"CUSTOM","GAMECUBE","NEXT GEN","PSX HD","VANILLA HD"},
 new[]{"JANELA","480p","960p","1440p","2160p / 4K"},new[]{"OFF","2x","4x","8x BETA"},new[]{"OFF","2x","4x","8x","16x"},
 new[]{"NATIVO / 30","60 FPS"},new[]{"AUTO","1280x720","1920x1080","2560x1440","3840x2160","TELA CHEIA"},
 new[]{"OFF","ON"},new[]{"OFF","ON"},new[]{"OFF","ON"},new[]{"4:3","16:9","JANELA"}};
 int[] values={0,4,2,4,1,0,1,1,1,1};bool gfxChanged=false;bool[] dirty=new bool[10];
 System.Collections.Generic.Dictionary<Control,Rectangle> logical=new System.Collections.Generic.Dictionary<Control,Rectangle>();
 float ox=0,oy=0,sceneTime=0;bool maximized=false;Image[] snakeFrames;long lastScene;bool artReady=false;Bitmap overlayCache;string overlayKey="";Rectangle exactNormal;bool pendingRestore=false;
 const int WM_SYSCOMMAND=0x112,SC_MINIMIZE=0xF020,SC_MAXIMIZE=0xF030,SC_RESTORE=0xF120,SC_CLOSE=0xF060;
 [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd,int msg,IntPtr w,IntPtr l);
 protected override CreateParams CreateParams {get{var p=base.CreateParams;p.Style|=0x00CF0000;return p;}}
 [StructLayout(LayoutKind.Sequential)] struct NativeRect {public int Left,Top,Right,Bottom;}
 protected override void WndProc(ref Message m){
  if(m.Msg==0x83){ // keep custom client title, retain the standard resizable system window
   if(m.WParam!=IntPtr.Zero&&WindowState==FormWindowState.Maximized){
    var work=System.Windows.Forms.Screen.FromHandle(Handle).WorkingArea;
    Marshal.StructureToPtr(new NativeRect{Left=work.Left,Top=work.Top,Right=work.Right,Bottom=work.Bottom},m.LParam,false);
   }
   m.Result=IntPtr.Zero;return;
  }
  if(m.Msg==0x84&&IsHandleCreated){
   long lp=m.LParam.ToInt64();var q=PointToClient(new Point((short)(lp&65535),(short)((lp>>16)&65535)));
   int e=8,hit=1;
   if(WindowState==FormWindowState.Normal){
    bool l=q.X<e,r=q.X>=ClientSize.Width-e,t=q.Y<e,b=q.Y>=ClientSize.Height-e;
    hit=t?(l?13:r?14:12):b?(l?16:r?17:15):l?10:r?11:1;
   }
   if(hit==1&&q.Y>=oy&&q.Y<oy+54*k&&q.X<ox+930*k)hit=2;
   m.Result=(IntPtr)hit;return;
  }
  if(m.Msg==WM_SYSCOMMAND){
   Trace("WM_SYSCOMMAND "+(m.WParam.ToInt64()&0xfff0).ToString("X"));
   int cmd=(int)m.WParam.ToInt64()&0xfff0;
   if(cmd==SC_MAXIMIZE&&WindowState==FormWindowState.Normal)exactNormal=Bounds;
   if(cmd==SC_RESTORE&&WindowState==FormWindowState.Maximized&&exactNormal.Width>0){
    pendingRestore=true;base.WndProc(ref m);
    if(!IsDisposed&&IsHandleCreated)BeginInvoke(new Action(()=>{if(!IsDisposed&&WindowState==FormWindowState.Normal){Bounds=exactNormal;pendingRestore=false;Relayout();}}));
    return;
   }
  }
  base.WndProc(ref m);
 }
 public static void TraceS(string t){Trace(t);}
 static void Trace(string t){if(Environment.GetEnvironmentVariable("MGSTT_CLOSE_TRACE")=="1")try{File.AppendAllText(Path.Combine(Path.GetTempPath(),"mgstt-close-trace.txt"),DateTime.Now.ToString("HH:mm:ss.fff")+" "+t+"\r\n");}catch{}}
 void Sys(int cmd){Trace("Sys "+cmd.ToString("X"));SendMessage(Handle,WM_SYSCOMMAND,(IntPtr)cmd,IntPtr.Zero);Trace("Sys volta");}
 void ToggleMax(){Sys(WindowState==FormWindowState.Maximized?SC_RESTORE:SC_MAXIMIZE);}
 protected override void OnLocationChanged(EventArgs e){base.OnLocationChanged(e);if(maxButton!=null&&WindowState==FormWindowState.Normal&&!pendingRestore&&!maximized)exactNormal=Bounds;}

 protected override void OnResize(EventArgs e){base.OnResize(e);if(maxButton==null||play==null||WindowState==FormWindowState.Minimized)return;maximized=WindowState==FormWindowState.Maximized;maxButton.Text=maximized?"\u2750":"\u25a1";Relayout();}
 void Relayout(){
  if(logical.Count==0)return;
  float prior=k;k=Math.Max(.25f,Math.Min(ClientSize.Width/(float)W,ClientSize.Height/(float)H));ox=(ClientSize.Width-W*k)*.5f;oy=(ClientSize.Height-H*k)*.5f;
  foreach(var kv in logical){var r=kv.Value;var b=kv.Key;b.SetBounds((int)(ox+r.X*k),(int)(oy+r.Y*k),(int)(r.Width*k),(int)(r.Height*k));if(Math.Abs(prior-k)>.015f){var old=b.Font;float pt;if(!fontPt.TryGetValue(b,out pt))pt=10;b.Font=new Font("Segoe UI Semibold",Math.Max(pt<10?6.5f:8,pt*k));old.Dispose();}}
  play.ShapeCircle();Invalidate();
 }
 void CycleGfx(int i){
  values[i]=(values[i]+1)%gfxOptions[i].Length;gfxChanged=true;dirty[i]=true;
  if(i==0&&values[0]!=0){int p=values[0];int w=values[5],vs=values[6],sh=values[7];values=p==1?new[]{1,1,0,0,0,w,vs,sh,0,0}:p==3?new[]{3,4,3,4,1,w,1,sh,1,0}:p==4?new[]{4,4,2,4,1,w,vs,sh,1,1}:new[]{2,4,2,4,1,w,vs,sh,1,1};foreach(int j in new[]{1,2,3,4,8,9})dirty[j]=true;}
  else if(i!=0&&i!=5&&i!=6&&i!=7)values[0]=0;
  PlaySound();RefreshSection();
 }
 void LoadGraphics(){
  if(installation==null)return;
  try{
   var d=new System.Collections.Generic.Dictionary<string,string>();foreach(var line in File.ReadAllLines(Core.Safe(Core.Root,installation.profile+"\\settings.ini"))){int i=line.IndexOf('=');if(i>0)d[line.Substring(0,i).Trim()]=line.Substring(i+1).Trim();}
   Func<string,int,int> get=(key,fallback)=>{string q;int n;return d.TryGetValue(key,out q)&&int.TryParse(q,out n)?n:fallback;};
   values[0]=get("preset",0)==1||get("preset",0)==2?get("preset",0):get("preset",0)==4?3:get("preset",0)==5?4:0;  // (preset 4 = PSX HD, option 3; 5 = VANILLA HD, option 4)
   values[1]=Math.Max(0,Math.Min(4,get("resolution",4)));values[2]=get("msaa",4)>=8?3:get("msaa",4)>=4?2:get("msaa",4)>=2?1:0;
   values[3]=Math.Max(0,Array.IndexOf(new[]{1,2,4,8,16},get("anisotropy",16)));values[4]=get("fps",60)==30?0:1;
   values[5]=get("fullscreen",0)!=0?5:0;
   if(values[5]==0)try{foreach(var l in File.ReadAllLines(Core.Safe(Core.Root,installation.profile+"\\launcher.ini"))){int w;if(l.StartsWith("launcher_window=")&&int.TryParse(l.Substring(16),out w)&&w>0&&w<5)values[5]=w;}}catch{}values[6]=get("vsync",1)!=0?1:0;values[7]=get("precompile_shaders",1)!=0?1:0;
   values[8]=get("custom_textures",1)!=0&&get("prefetch_textures",1)!=0?1:0;values[9]=get("aspect",1)==0?0:get("aspect",1)==5?2:1;
   backend=get("backend",1)==2?1:0;
   string lang;if(d.TryGetValue("language",out lang)){int j=Array.IndexOf(codes,lang);if(j>=0)locale=j;}
  }catch{}
 }
 string GraphicsArgs(){
  string[] pairs={"","resolution="+values[1],"msaa="+new[]{1,2,4,8}[values[2]],"anisotropy="+new[]{1,2,4,8,16}[values[3]],"fps="+(values[4]==0?30:60),"fullscreen="+(values[5]==5?1:0),"vsync="+values[6],"precompile_shaders="+values[7],"custom_textures="+values[8]+";prefetch_textures="+values[8],"aspect="+new[]{0,1,5}[values[9]]};
  var list=new System.Collections.Generic.List<string>();for(int i=1;i<10;i++)if(dirty[i])list.Add(pairs[i]);
  // a chosen preset goes to the game whole (apply_preset: vanilla rest, mods, sides...), not only these keys
  if(values[0]!=0&&dirty[0]){int pv=values[0]==3?4:values[0]==4?5:values[0];list.Add("preset="+pv);list.Add("apply_preset="+pv);}
  else if(dirty[1]||dirty[2]||dirty[3]||dirty[4]||dirty[8]||dirty[9])list.Add("preset=0");return String.Join(";",list.ToArray());
 }

 void DrawSnakeBackdrop(Graphics g){
  if(snakeFrames==null||snakeFrames[0]==null)return;
  int a=reduceMotion?0:((int)sceneTime)%4;int[] seq={0,1,2,1,0};float mix=reduceMotion?0:sceneTime-(int)sceneTime;
  var dst=new Rectangle(0,54,W,571);g.DrawImage(snakeFrames[seq[a]],dst);
  if(mix>.01f){using(var attrs=new System.Drawing.Imaging.ImageAttributes()){var m=new System.Drawing.Imaging.ColorMatrix();m.Matrix33=mix;attrs.SetColorMatrix(m);var im=snakeFrames[seq[a+1]];g.DrawImage(im,dst,0,0,im.Width,im.Height,GraphicsUnit.Pixel,attrs);}}
  Fill(g,dst,Color.FromArgb(108,7,16,19));
 }
 // the background snakes: 214 frames at 24/s (tools/interp_cobras.py: the 36 native shots at 4/s, repeats
 // dropped, the frames between made by optical flow) decoded and scaled on SnakeReel's own thread; the window only
 // copies the ready picture. MGSTT_REEL_OLD=1 = counter-proof (the old 4/s shots, decoded on the window's thread).
 SnakeReel reel;int reelSeen=-1;Bitmap baseCache;Size baseSize;
 static readonly bool reelOld=Environment.GetEnvironmentVariable("MGSTT_REEL_OLD")=="1";
 Image motionFrame;int motionIndex=-1;string[] motionResources;
 void AdvanceNativeMotion(double seconds){
  if(motionResources==null||motionResources.Length<2)return;
  int index=reduceMotion?0:(int)(seconds*4)%motionResources.Length;
  if(index==motionIndex)return;
  var next=LoadArt(motionResources[index]);if(next==null)return;
  if(motionFrame!=null)motionFrame.Dispose();motionFrame=next;motionIndex=index;
 }
 Rectangle ReelRect(){return new Rectangle((int)Math.Round(ox),(int)Math.Round(oy+54*k),(int)Math.Round(W*k),(int)Math.Round(571*k));}
 void EnsureBase(){
  var cs=ClientSize;if(baseCache!=null&&baseSize==cs)return;
  if(baseCache!=null)baseCache.Dispose();baseSize=cs;baseCache=new Bitmap(Math.Max(1,cs.Width),Math.Max(1,cs.Height),System.Drawing.Imaging.PixelFormat.Format32bppPArgb);
  using(var g=Graphics.FromImage(baseCache)){g.Clear(bg);g.TranslateTransform(ox,oy);g.ScaleTransform(k,k);using(var b=new LinearGradientBrush(new Rectangle(0,0,W,H),Color.FromArgb(19,34,39),bg,28))g.FillRectangle(b,0,0,W,H);}
 }
 void Radio(Graphics g,float x,float y){
  T(g,"SIGNAL / LOCAL",x,y,9,muted,FontStyle.Regular,"Consolas");
  for(int i=0;i<26;i++){float a=reduceMotion?.3f:(float)Math.Abs(Math.Sin(i*.62+sceneTime*1.9)*Math.Cos(i*.29-sceneTime));float h=3+12*a;Fill(g,new RectangleF(x+i*4,y+21-h/2,2,h),Color.FromArgb(95+(int)(100*a),107,201,186));}
 }

 ToolTip hints=new ToolTip();
 TacticalButton[] SideItems(){return new[]{nav[0],nav[1],nav[2],nav[3],nav[4],nav[5],exitNav,backNav,renderNav,audioNav,motionNav};}
 void SwitchSidebar(bool show){
  if(preferences==show||sidebarPhase==1)return;
  sidebarTarget=show;PlaySound();
  if(reduceMotion){ApplySidebar(show);return;}
  sidebarPhase=1;sidebarTransition.Restart();
 }
 void ApplySidebar(bool show){
  if(show)lastMain=section;
  preferences=show;section=show?1:lastMain;
  sidebarPhase=reduceMotion?0:2;sidebarTransition.Restart();transition.Restart();
  RefreshSection();
 }

 void ToggleSound(){sound=!sound;UiSound.Muted=!sound;Lang.SetIni(profDir,"ui_sound",sound?"1":"0");soundButton.Muted=!sound;soundButton.AccessibleName=sound?"Silenciar sons":"Ativar sons";soundButton.Invalidate();if(sound)PlaySound();RefreshSection();}
 void ToggleMotion(){reduceMotion=!reduceMotion;Lang.SetIni(profDir,"ui_motion",reduceMotion?"0":"1");if(reduceMotion){play.Pulse=0;play.Invalidate();}RefreshSection();}
 float SelectedRow(){if(!preferences)return section==2?253:section==7?313:193;return section==3?193:section==5?289:section==6?337:section==4?385:241;}

 TacticalButton[] nav=new TacticalButton[6]; TacticalButton dx,vk,play,open,close,min; Point drag;

 string[] names={"01   IN\u00cdCIO","02   CONFIGURA\u00c7\u00d5ES","03   ARQUIVOS","04   IDIOMA","05   SOBRE","06   SAVES"};
 string[] codes={"pt-br","en","fr","de","es","it","ja","ko"};
 string[] languageNames={"PORTUGU\u00caS BR","ENGLISH","FRAN\u00c7AIS","DEUTSCH","ESPA\u00d1OL","ITALIANO","\u65e5\u672c\u8a9e","\ud55c\uad6d\uc5b4"};
 int[] editions={-1,0,1,2,3,4,5,-1};
 int locale=0,art=0,page=0;bool manual=false,turning=false,sound=true;float angle=0,targetAngle=0;int lastX;Image back,spine,manualFront,manualBack,manualPage;
 TacticalButton[] languages=new TacticalButton[8];TacticalButton manualButton,previous,next,soundButton;
 // first start: the language picker (Lang.cs); the choice goes to Profile\launcher.ini ui_language= and to the game
 bool askLang=false;TacticalButton[] firstLang=new TacticalButton[8];string profDir,ver=Updater.CurrentVersion;
 readonly Color amber=Color.FromArgb(225,174,91);
 System.Windows.Forms.Timer motion=new System.Windows.Forms.Timer{Interval=16};
 System.Diagnostics.Stopwatch transition=System.Diagnostics.Stopwatch.StartNew();
 System.Media.SoundPlayer clickSound,backSound;
 string[] artifactNames={"USA / EN","PAL / FR","PAL / DE","PAL / ES","PAL / IT","JAP / JA"};
 string[] headings={"IN\u00cdCIO","CONFIGURA\u00c7\u00d5ES","ARQUIVOS","IDIOMA","SOBRE"};
 string[][] translatedNav={
 new[]{"IN\u00cdCIO","CONFIGURA\u00c7\u00d5ES","ARQUIVOS","IDIOMA","SOBRE","SAVES"},
 new[]{"HOME","SETTINGS","FILES","LANGUAGE","ABOUT","SAVES"},
 new[]{"ACCUEIL","PARAM\u00c8TRES","FICHIERS","LANGUE","\u00c0 PROPOS","SAUVEGARDES"},
 new[]{"START","OPTIONEN","DATEIEN","SPRACHE","INFO","SPIELST\u00c4NDE"},
 new[]{"INICIO","AJUSTES","ARCHIVOS","IDIOMA","ACERCA DE","PARTIDAS"},
 new[]{"HOME","IMPOSTAZIONI","FILE","LINGUA","INFO","SALVATAGGI"},
 new[]{"\u30db\u30fc\u30e0","\u8a2d\u5b9a","\u30d5\u30a1\u30a4\u30eb","\u8a00\u8a9e","\u60c5\u5831","\u30bb\u30fc\u30d6"},
 new[]{"\ud648","\uc124\uc815","\ud30c\uc77c","\uc5b8\uc5b4","\uc815\ubcf4","\uc138\uc774\ube0c"}};
 void PlaySound(bool back=false){if(!sound)return;try{if(back&&backSound==null)backSound=Audio("ui_exit.wav");if(!back&&clickSound==null)clickSound=Audio("ui_cursor.wav");var p=back?backSound:clickSound;if(p!=null)p.Play();}catch{}}
 System.Media.SoundPlayer Audio(string name){try{var s=LauncherArt.Open(name);if(s==null)return null;var p=new System.Media.SoundPlayer(s);p.Load();return p;}catch{return null;}}
 void Swap(ref Image image,string name){if(image!=null)image.Dispose();image=LoadArt(name);}
 int InstalledArt(){if(installation!=null&&(installation.region=="JAP"||installation.region=="KO"))return 5;return 0;}
 void PickLocale(int i){
  locale=i;Lang.Code=codes[i];art=editions[i]<0?InstalledArt():editions[i];
  foreach(var im in new[]{cover,back,spine,manualFront,manualBack,manualPage})if(im!=null)im.Dispose();
  cover=back=spine=manualFront=manualBack=manualPage=null;manual=false;page=0;targetAngle=angle=0;
  if(artReady)cover=LoadArt(art+"-front");
  transition.Restart();if(artReady)PlaySound();RefreshSection();
 }
 void UpdatePage(){
  if(manual){
   if(art==0)Swap(ref manualPage,"usa-page-"+page.ToString("00"));
   else if(page==0&&manualFront==null)manualFront=LoadArt(art+"-manualfront");
   else if(page==1&&manualBack==null)manualBack=LoadArt(art+"-manualback");
  }else if(manualPage!=null){manualPage.Dispose();manualPage=null;}
  overlayKey="";RefreshSection();
 }
 void ChangeSection(int i){if(section==i||sidebarPhase==1)return;section=i;transition.Restart();PlaySound();RefreshSection();}
 void Cube(Graphics g,float x,float y){
  Color[] colors={Color.FromArgb(42,218,212),Color.FromArgb(94,225,126),Color.FromArgb(159,92,235)};
  PointF[][] faces={new[]{new PointF(x,y+8),new PointF(x+15,y),new PointF(x+30,y+8),new PointF(x+15,y+16)},new[]{new PointF(x,y+8),new PointF(x+15,y+16),new PointF(x+15,y+33),new PointF(x,y+25)},new[]{new PointF(x+15,y+16),new PointF(x+30,y+8),new PointF(x+30,y+25),new PointF(x+15,y+33)}};
  for(int f=0;f<3;f++){var q=faces[f];for(int i=0;i<3;i++)for(int j=0;j<3;j++){
    Func<float,float,PointF> pt=(a,b)=>new PointF(q[0].X+(q[1].X-q[0].X)*a+(q[3].X-q[0].X)*b,q[0].Y+(q[1].Y-q[0].Y)*a+(q[3].Y-q[0].Y)*b);
    var r=new[]{pt((i+.04f)/3,(j+.04f)/3),pt((i+.96f)/3,(j+.04f)/3),pt((i+.96f)/3,(j+.96f)/3),pt((i+.04f)/3,(j+.96f)/3)};
    using(var br=new SolidBrush(Color.FromArgb(205+((i+j)%2)*50,colors[f])))g.FillPolygon(br,r);
  }}
 }
 void DrawCase(Graphics g){
  if(manual){Image im=art==0?manualPage:(page==0?manualFront:manualBack);if(im!=null){float h=408,w=Math.Min(340,im.Width*h/im.Height);g.DrawImage(im,905-w/2,101,w,h);}return;}
  if(cover==null)return;double a=angle*Math.PI/180;float co=(float)Math.Cos(a),si=(float)Math.Sin(a);float h2=392,w2=Math.Min(288,cover.Width*h2/cover.Height);
  if(co<0&&back==null)back=LoadArt(art+"-back");if(Math.Abs(si)>.05f&&spine==null)spine=LoadArt(art+"-spine");
  float half=w2/2,depth=15;float cx=905,top=112;float dx=co*half,ds=si*depth;bool front=co>=0;Image face=front?cover:back;float lo=cx-Math.Abs(dx),hi=cx+Math.Abs(dx);
  using(var shadow=new SolidBrush(Color.FromArgb(65,0,0,0)))g.FillEllipse(shadow,765,490,280,29);
  if(spine!=null&&Math.Abs(ds)>1){float edge=si>=0?hi:lo;float outer=edge+(si>=0?Math.Abs(ds):-Math.Abs(ds));float left=Math.Min(edge,outer);g.DrawImage(spine,new PointF[]{new PointF(left,top+4),new PointF(left+Math.Abs(ds),top),new PointF(left,top+h2+4)});}
  if(face!=null&&hi-lo>1)g.DrawImage(face,new PointF[]{new PointF(lo,top),new PointF(hi,top),new PointF(lo,top+h2)});
  using(var pn=new Pen(Color.FromArgb(185,140,163,162)))g.DrawRectangle(pn,lo,top,Math.Max(1,hi-lo),h2);
 }

 public LauncherVisual(bool preview){
  this.preview=preview; Text="MGSTT 2.1 | Launcher";FormBorderStyle=FormBorderStyle.None;MaximizeBox=true;MinimizeBox=true;MinimumSize=new Size(760,460);StartPosition=FormStartPosition.CenterScreen;AutoScaleMode=AutoScaleMode.None;DoubleBuffered=true;BackColor=bg;
  Rectangle wa=System.Windows.Forms.Screen.FromPoint(Cursor.Position).WorkingArea; k=Math.Min(1.15f,Math.Min((wa.Width-40f)/W,(wa.Height-40f)/H));k=Math.Max(.55f,k);ClientSize=new Size((int)(W*k),(int)(H*k));StartPosition=FormStartPosition.Manual;Location=new Point(wa.Left+(wa.Width-Width)/2,wa.Top+(wa.Height-Height)/2);
  try{Icon=Icon.ExtractAssociatedIcon(Application.ExecutablePath);}catch{}
  // Audio loaded on first interaction.
  message=preview?"PR\u00c9VIA VISUAL  /  INICIALIZA\u00c7\u00c3O DESABILITADA":"INSTALA\u00c7\u00c3O LOCAL";
  if(!preview)try{installation=Core.VerifyLayout(Core.Root);}catch(Exception ex){message=Core.Friendly(ex);}
  if(installation!=null)try{profDir=Core.Safe(Core.Root,installation.profile);ver=Updater.InstalledVersion(Core.Root);}catch{}
  for(int i=0;i<6;i++){int j=i;nav[i]=Btn(names[i],29,navPositions[i],215,43,()=>{if(j==1)SwitchSidebar(true);else ChangeSection(j==5?7:j);});nav[i].NavIndex=i==5?9:i;}
  // SAVES (12/12/2026): saves do GameCube de qualquer região, convertidos na hora para a edição instalada
  scanSaves=Btn("PROCURAR NO DOLPHIN",292,192,200,42,ScanDolphin);Small(scanSaves,7.6f);
  pickSaves=Btn("ESCOLHER ARQUIVO",500,192,200,42,PickSaveFiles);Small(pickSaves,7.6f);
  for(int i=0;i<6;i++){int j=i;saveRows[i]=Btn("",292,244+i*40,408,36,()=>ToggleSave(j));Small(saveRows[i],8f);}
  savesPrev=Btn("<",618,486,38,28,()=>{if(savesPage>0){savesPage--;PlaySound();RefreshSection();}});
  savesNext=Btn(">",662,486,38,28,()=>{if((savesPage+1)*6<found.Count){savesPage++;PlaySound();RefreshSection();}});
  importSaves=Btn("IMPORTAR",292,524,408,46,ImportSelected);importSaves.Primary=true;
  AllowDrop=true;
  DragEnter+=(s,e)=>{if(!askLang&&!preview&&installation!=null&&e.Data.GetDataPresent(DataFormats.FileDrop))e.Effect=DragDropEffects.Copy;};
  DragDrop+=(s,e)=>{if(e.Data.GetData(DataFormats.FileDrop) is string[] f)LoadSaves(f,true);};
  exitNav=Btn("SAIR",29,450,215,40,()=>{Trace("SAIR");Close();});exitNav.NavIndex=5;
  backNav=Btn("VOLTAR",29,450,215,40,()=>SwitchSidebar(false));backNav.NavIndex=6;
  renderNav=Btn("GR\u00c1FICOS",29,241,215,43,()=>ChangeSection(1));renderNav.NavIndex=1;
  audioNav=Btn("SOM",29,289,215,43,()=>ChangeSection(5));audioNav.NavIndex=7;
  motionNav=Btn("ANIMA\u00c7\u00d5ES",29,337,215,43,()=>ChangeSection(6));motionNav.NavIndex=8;
  soundPref=Btn("SOM ATIVADO",292,305,354,48,ToggleSound);
  motionPref=Btn("ANIMA\u00c7\u00d5ES SUAVES",292,305,354,48,ToggleMotion);
  KeyPreview=true;KeyDown+=(s,e)=>{if(e.KeyCode==Keys.Escape&&preferences){SwitchSidebar(false);e.Handled=true;}};

  dx=Btn("DIRECTX 12",292,438,173,48,()=>{backend=0;RefreshSection();});
  vk=Btn("VULKAN",473,438,173,48,()=>{backend=1;RefreshSection();});
  play=Btn("JOGAR",1010,509,72,72,StartGame);play.RoundPlay=true;play.ShapeCircle();hints.SetToolTip(play,"Jogar");
  open=Btn("ABRIR PASTA",292,523,354,55,()=>{if(installation!=null)Process.Start("explorer.exe",Core.Root);});
  updateBtn=Btn("ATUALIZAR",292,590,354,38,ApplyUpdate);updateBtn.Visible=false;updateBtn.Primary=true;
  close=Btn("X",1065,15,35,30,()=>{Trace("X");Close();});maxButton=Btn("\u25a1",1022,15,35,30,ToggleMax);min=Btn("-",979,15,35,30,()=>{WindowState=FormWindowState.Minimized;});
  for(int i=0;i<8;i++){int j=i;languages[i]=Btn(languageNames[i],292+(i%2)*181,205+(i/2)*51,173,43,()=>{PickLocale(j);Lang.SetIni(profDir,"ui_language",codes[j]);});}
  for(int i=0;i<8;i++){int j=i;firstLang[i]=Btn(Lang.Names[i],338+(i%2)*226,242+(i/2)*58,218,48,()=>ChooseFirstLanguage(j));firstLang[i].Visible=false;}
  manualButton=Btn("MANUAL",737,534,170,35,()=>{manual=!manual;page=0;UpdatePage();PlaySound();});
  manualButton.BookStyle=true;
  previous=Btn("<",908,527,48,40,()=>{if(page>0)page--;UpdatePage();PlaySound();});
  next=Btn(">",968,527,48,40,()=>{if(page<(art==0?39:1))page++;UpdatePage();PlaySound();});
  soundButton=Btn("Som",936,14,35,30,ToggleSound);soundButton.AudioIcon=true;hints.SetToolTip(soundButton,"Ativar ou silenciar som do launcher");
  for(int i=0;i<10;i++){int j=i;gfx[i]=Btn("",292+(i%2)*181,180+(i/2)*77,173,43,()=>CycleGfx(j));hints.SetToolTip(gfx[i],"Clique para alternar a op\u00e7\u00e3o");}
  // Media is deferred until the native window has appeared.
  LoadGraphics();
  {string saved=Lang.Saved(profDir);if(saved!=null)locale=Math.Max(0,Array.IndexOf(codes,saved));else askLang=true;}
  Lang.Code=codes[locale];  // (13/12) the texts drawn with Lang.S (SAVES, notes, errors) follow the chosen language too
  try{foreach(var l in File.ReadAllLines(Path.Combine(profDir,"launcher.ini"))){if(l=="ui_sound=0")sound=false;if(l=="ui_motion=0")reduceMotion=true;}}catch{}
  soundButton.Muted=!sound;UiSound.Muted=!sound;TacticalButton.HoverSound=()=>UiSound.Play(UiSound.Kind.Hover);
  Shown+=(s,e)=>BeginInvoke(new Action(()=>{
   if(IsDisposed)return;artReady=true;
   cover=LoadArt(art+"-front");
   snakeFrames=new[]{LoadArt("snake-0"),LoadArt("snake-1"),LoadArt("snake-2")};
   if(reelOld){
    motionResources=Array.FindAll(LauncherArt.Names(),x=>x.StartsWith("native-frame-"));Array.Sort(motionResources,StringComparer.Ordinal);
    AdvanceNativeMotion(0);
   }
   StartUpdateCheck();
   if(!reelOld){reel=SnakeReel.FromResources("snake-motion-",24,Color.FromArgb(108,7,16,19));if(reel!=null){reel.Resize(ReelRect().Size);reel.Still=reduceMotion;reel.Start();}}
   Invalidate();
  }));
  motion.Tick+=(s,e)=>{
   if(WindowState==FormWindowState.Minimized||!Visible)return;
   foreach(var item in nav)if(item!=null&&item.Visible)item.AnimateNav();
   foreach(var item in new[]{exitNav,backNav,renderNav,audioNav,motionNav})if(item.Visible)item.AnimateNav();
   float row=SelectedRow(),ny=row-navY;bool redraw=false;
   if(Math.Abs(ny)>.15f){navY+=reduceMotion?ny:ny*.24f;redraw=true;}else if(navY!=row){navY=row;redraw=true;}
   if(sidebarPhase!=0){
    float progress=reduceMotion?1:Math.Min(1,sidebarTransition.ElapsedMilliseconds/(sidebarPhase==1?155f:270f));
    bool outgoing=sidebarPhase==1;float reveal=outgoing?1-progress:1-(1-progress)*(1-progress);
    sidebarOffset=(outgoing?-12:12)*(1-reveal);
    foreach(var item in SideItems())if(item.Visible){item.Left=(int)(ox+(29+sidebarOffset)*k);item.Reveal=reveal;item.Invalidate();}
    if(progress>=1){if(outgoing)ApplySidebar(sidebarTarget);else {sidebarPhase=0;sidebarOffset=0;}}
    redraw=true;
   }
   if(play.Visible&&WindowState!=FormWindowState.Minimized&&!reduceMotion&&pulseClock.ElapsedMilliseconds-lastPulse>=32){lastPulse=pulseClock.ElapsedMilliseconds;play.Pulse=(float)(pulseClock.Elapsed.TotalSeconds*1.9);play.Invalidate();}

   float d=targetAngle-angle;if(Math.Abs(d)>.15f){angle+=reduceMotion?d:d*.20f;redraw=true;}
   if(reel!=null){reel.Paused=WindowState==FormWindowState.Minimized;reel.Slow=Form.ActiveForm!=this;reel.Still=reduceMotion;int v=reel.Version;if(v!=reelSeen){reelSeen=v;sceneTime=(float)(pulseClock.Elapsed.TotalSeconds*.65);redraw=true;}}
   else if(!reduceMotion&&WindowState!=FormWindowState.Minimized&&pulseClock.ElapsedMilliseconds-lastScene>=83){lastScene=pulseClock.ElapsedMilliseconds;sceneTime=(float)(pulseClock.Elapsed.TotalSeconds*.65);AdvanceNativeMotion(pulseClock.Elapsed.TotalSeconds);redraw=true;}
   if(redraw||(!reduceMotion&&transition.ElapsedMilliseconds<330))Invalidate();
  };motion.Start();
  MouseDown+=(s,e)=>{if(e.Button==MouseButtons.Left&&!askLang&&StatusRect().Contains(e.Location)){ForceUpdateCheck();return;}if(e.Button==MouseButtons.Left&&!askLang&&!manual&&e.X-ox>716*k&&e.X-ox<1094*k&&e.Y-oy>78*k&&e.Y-oy<510*k){turning=true;lastX=e.X;Capture=true;}};
  MouseMove+=(s,e)=>{if(Capture&&turning&&e.Button==MouseButtons.Left){targetAngle+=(e.X-lastX)/k*.75f;lastX=e.X;Invalidate();}};
  MouseUp+=(s,e)=>{turning=false;Capture=false;};
  MouseMove+=(s,e)=>{if(!Capture)Cursor=!askLang&&CanCheck()&&StatusRect().Contains(e.Location)?Cursors.Hand:Cursors.Default;};
  PickLocale(locale);
 }
 static Image LoadArt(string n){using(var stream=LauncherArt.Open(n)){if(stream==null)return null;using(var im=Image.FromStream(stream))return new Bitmap(im);}}
 TacticalButton Btn(string text,int x,int y,int w,int h,Action action){
  var b=new TacticalButton{Text=text,Location=new Point((int)(x*k),(int)(y*k)),Size=new Size((int)(w*k),(int)(h*k)),Font=new Font("Segoe UI Semibold",Math.Max(8,10*k),FontStyle.Regular,GraphicsUnit.Point),AccessibleName=text};
  b.Click+=(s,e)=>action(); Controls.Add(b);logical[b]=new Rectangle(x,y,w,h);return b;
 }
 void RefreshSection(){
  for(int i=0;i<6;i++){nav[i].Text=translatedNav[locale][i];nav[i].AccessibleName=nav[i].Text;nav[i].Visible=preferences?(i==3||i==4):(i==0||i==1||i==2||i==5);nav[i].Selected=i==5?section==7:i==section;nav[i].Invalidate();}
  RefreshSaves();
  exitNav.Text=Lang.S("SAIR");backNav.Text=Lang.S("VOLTAR");renderNav.Text=Lang.S("GR\u00c1FICOS");audioNav.Text=Lang.S("SOM");motionNav.Text=Lang.S("ANIMA\u00c7\u00d5ES");open.Text=Lang.S("ABRIR PASTA");
  foreach(var b in new[]{exitNav,backNav,renderNav,audioNav,motionNav,open})b.AccessibleName=b.Text;
  hints.SetToolTip(play,Lang.S("Jogar"));hints.SetToolTip(soundButton,Lang.S("Ativar ou silenciar som do launcher"));
  exitNav.Visible=!preferences;backNav.Visible=renderNav.Visible=audioNav.Visible=motionNav.Visible=preferences;
  nav[0].TabIndex=0;nav[2].TabIndex=1;nav[5].TabIndex=2;nav[4].TabIndex=2;nav[1].TabIndex=3;exitNav.TabIndex=4;
  nav[3].TabIndex=0;renderNav.TabIndex=1;audioNav.TabIndex=2;motionNav.TabIndex=3;backNav.TabIndex=4;
  dx.TabIndex=10;vk.TabIndex=11;play.TabIndex=12;manualButton.TabIndex=13;
  for(int i=0;i<8;i++)languages[i].TabIndex=10+i;
  renderNav.Selected=section==1;audioNav.Selected=section==5;motionNav.Selected=section==6;
  soundPref.Visible=preferences&&section==5;motionPref.Visible=preferences&&section==6;
  soundPref.Text=Lang.S(sound?"SOM ATIVADO":"SOM DESATIVADO");
  motionPref.Text=Lang.S(reduceMotion?"MOVIMENTO REDUZIDO":"ANIMA\u00c7\u00d5ES SUAVES");
  soundPref.Selected=sound;motionPref.Selected=!reduceMotion;soundPref.Invalidate();motionPref.Invalidate();
  for(int i=0;i<8;i++){languages[i].Visible=section==3;languages[i].Selected=i==locale;languages[i].Invalidate();}
  manualButton.Text=Lang.S(manual?"CAPA":"MANUAL");previous.Visible=next.Visible=manual;previous.Enabled=page>0;next.Enabled=page<(art==0?39:1);
  for(int i=0;i<10;i++){gfx[i].Visible=preferences&&section==1;gfx[i].Text=Lang.S(gfxOptions[i][values[i]])+"  >";gfx[i].Invalidate();}
  bool inGraphics=preferences&&section==1;
  dx.Visible=vk.Visible=section==0||inGraphics;
  logical[dx]=inGraphics?new Rectangle(475,116,79,30):new Rectangle(292,438,173,48);
  logical[vk]=inGraphics?new Rectangle(560,116,86,30):new Rectangle(473,438,173,48);
  dx.Text=inGraphics?"DX12":"DIRECTX 12";vk.Text="VULKAN";
  foreach(var item in new[]{dx,vk}){var r=logical[item];item.SetBounds((int)(ox+r.X*k),(int)(oy+r.Y*k),(int)(r.Width*k),(int)(r.Height*k));}dx.Selected=backend==0;vk.Selected=backend==1;dx.Invalidate();vk.Invalidate();
  play.Visible=!preferences&&section==0&&!manual;play.Enabled=!preview&&installation!=null&&!running;
  open.Visible=section==2;open.Enabled=installation!=null;
  updateBtn.Visible=pendingUpdate!=null&&!preferences&&section==0&&!manual;updateBtn.Enabled=!updating&&!running;
  if(pendingUpdate!=null)updateBtn.Text=updating?Lang.S("ATUALIZANDO\u2026"):Lang.F("ATUALIZAR PARA {0}",pendingUpdate.version);
  // the first-start picker: only its buttons and the window's own
  foreach(var b in firstLang)b.Visible=askLang;
  if(!askLang){soundButton.Visible=true;manualButton.Visible=true;}
  if(askLang)foreach(Control c in Controls)if(Array.IndexOf(firstLang,c)<0&&c!=close&&c!=min&&c!=maxButton)c.Visible=false;
  Invalidate();
 }
 // updates from the project's GitHub (Updater.cs): checked in the background, applied only with the game closed
 TacticalButton updateBtn;UpdateManifest pendingUpdate;bool updating=false;
 void StartUpdateCheck(){
  if(preview||installation==null)return;
  try{var old=Path.Combine(Core.Root,"update","backup");if(Directory.Exists(old))Directory.Delete(old,true);}catch{}  // (this start proves the last update good)
  RunUpdateCheck(false);
 }
 bool checking=false;Stopwatch checkClock=new Stopwatch();
 bool CanCheck(){return !preview&&installation!=null&&!checking&&!updating&&!running&&pendingUpdate==null&&Updater.Enabled;}
 void ForceUpdateCheck(){if(!CanCheck())return;PlaySound();RunUpdateCheck(true);}
 void RunUpdateCheck(bool force){
  checking=true;checkClock.Restart();Invalidate();
  Updater.CheckAsync(Core.Root,force).ContinueWith(t=>{try{if(IsDisposed||!IsHandleCreated)return;BeginInvoke(new Action(()=>{
   checking=false;var r=t.Status==System.Threading.Tasks.TaskStatus.RanToCompletion?t.Result:null;
   if(r!=null){pendingUpdate=r;message=Lang.F("ATUALIZA\u00c7\u00c3O {0} DISPON\u00cdVEL",r.version);UiSound.Play(UiSound.Kind.Alert);}
   else if(force)message=Lang.S("NENHUMA ATUALIZA\u00c7\u00c3O NOVA");
   RefreshSection();}));}catch{}});
 }
 void ChooseFirstLanguage(int j){if(!askLang)return;askLang=false;PickLocale(j);Lang.SetIni(profDir,"ui_language",codes[j]);UiSound.Play(UiSound.Kind.Choose);RefreshSection();}
 void ApplyUpdate(){
  if(pendingUpdate==null||updating||installation==null)return;
  if(running){message=Lang.S("FECHE O JOGO ANTES DE ATUALIZAR");Invalidate();return;}
  updating=true;RefreshSection();var m=pendingUpdate;var inst=installation;
  System.Threading.Tasks.Task.Run(()=>Updater.Apply(Core.Root,inst,m,(f,txt)=>{try{BeginInvoke(new Action(()=>{message=Lang.Phase(txt).ToUpperInvariant()+"  "+(int)(f*100)+"%";Invalidate();}));}catch{}}))
   .ContinueWith(t=>{try{BeginInvoke(new Action(()=>{
    updating=false;string err=t.IsFaulted?Core.Friendly(t.Exception.GetBaseException()):t.Result;
    if(err!=null){message=Lang.S(err).ToUpperInvariant();RefreshSection();return;}
    message=Lang.F("ATUALIZADO PARA {0}: REINICIANDO",m.version);UiSound.Play(UiSound.Kind.Choose);Invalidate();
    try{Process.Start(new ProcessStartInfo(Path.Combine(Core.Root,"MGSTT.exe")){WorkingDirectory=Core.Root,UseShellExecute=true});}catch{}
    snapDone=true;Close();
   }));}catch{}});
 }
 void StartGame(){
  if(preview||installation==null||running)return;
  running=true;RefreshSection();
  try{
   // the window size is the launcher's own (kept in launcher.ini, sent each start); the graphics keys go once:
   // after a start they are the game's again (before, every PLAY wrote them back over what was changed in the game)
   string win=values[5]>0&&values[5]<5?gfxOptions[5][values[5]]:"";
   Lang.SetIni(profDir,"launcher_window",values[5].ToString());  // (the other keys stay: ui_language, ui_sound, ui_motion)
   UiSound.Play(UiSound.Kind.Launch);
   var process=Core.Launch(installation,backend==0?"1":"2",gfxChanged?GraphicsArgs():"",win,codes[locale]);
   gfxChanged=false;Array.Clear(dirty,0,dirty.Length);
   process.Exited+=(s,e)=>{try{if(!IsDisposed&&IsHandleCreated)BeginInvoke(new Action(()=>{running=false;message="JOGO ENCERRADO";LoadGraphics();RefreshSection();}));}catch(InvalidOperationException){}process.Dispose();};
   process.EnableRaisingEvents=true;message="OPERA\u00c7\u00c3O INICIADA";Invalidate();
  }catch(Exception ex){running=false;message=Core.Friendly(ex);RefreshSection();}
 }
 // ---------- SAVES: saves do GameCube de qualquer região para a edição instalada (SaveImport.cs) ----------
 TacticalButton scanSaves,pickSaves,importSaves,savesPrev,savesNext;TacticalButton[] saveRows=new TacticalButton[6];
 Dictionary<Control,float> fontPt=new Dictionary<Control,float>();  // botões com fonte menor (os outros: 10 pt)
 void Small(TacticalButton b,float pt){fontPt[b]=pt;var old=b.Font;b.Font=new Font("Segoe UI Semibold",Math.Max(6.5f,pt*k));old.Dispose();}
 List<CardSave> found=new List<CardSave>();int savesPage=0,saveStamp=0;Func<string> savesNote=()=>"";string savesCardInfo="";  // (the note is made again in the current language at each paint)
 char OurRegion(){return installation==null?'E':SaveImport.RegionOfInstall(installation.region);}
 string OurCardPath(){return installation==null||profDir==null?null:SaveImport.CardPath(profDir,OurRegion());}
 // o jogo aberto (por este launcher ou não) regravaria o cartão por cima
 bool GameOpen(){
  if(running)return true;
  // (13/12) the game is bin\\MGSTT.exe, the launcher MGSTT.exe: same name, so the game is the process with the game's own path
  try{string want=Path.GetFullPath(Core.Safe(Core.Root,installation.exe));int me=Process.GetCurrentProcess().Id;
   foreach(var p in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(installation.exe))){try{if(p.Id!=me&&string.Equals(Path.GetFullPath(p.MainModule.FileName),want,StringComparison.OrdinalIgnoreCase))return true;}catch{}finally{p.Dispose();}}}catch{}
  return false;
 }
 // marca os que cabem no cartão (os mais novos primeiro); os que o cartão já tem ficam desmarcados
 void MarkFitting(){
  var names=new HashSet<string>();int free=59-SaveImport.Reserve;  // (sempre sobra lugar para 1 save novo)
  try{bool ex;var card=SaveImport.OurCard(OurCardPath(),out ex);if(card!=null){foreach(var s in SaveImport.OurSaves(card))names.Add(s.Name);free=SaveImport.FreeBlocks(card)-SaveImport.Reserve;}}catch{}
  foreach(var s in found){s.Present=names.Contains(s.Name);int blocks=(s.Gci.Length-SaveImport.E)/SaveImport.B;s.Selected=s.Ok&&!s.Present&&blocks<=free;if(s.Selected)free-=blocks;}
 }
 void RefreshSaves(){
  bool inSaves=!preferences&&section==7&&!askLang;
  bool can=!preview&&installation!=null;
  scanSaves.Text=Lang.S("PROCURAR NO DOLPHIN");pickSaves.Text=Lang.S("ESCOLHER ARQUIVO");
  scanSaves.Visible=pickSaves.Visible=importSaves.Visible=inSaves;scanSaves.Enabled=pickSaves.Enabled=can;
  int sel=found.Count(s=>s.Selected&&s.Ok);
  importSaves.Text=sel>0?Lang.F("IMPORTAR {0} SAVES",sel):Lang.S("IMPORTAR");importSaves.Enabled=can&&sel>0;
  char ours=OurRegion();
  for(int i=0;i<6;i++){
   int idx=savesPage*6+i;var b=saveRows[i];b.Visible=inSaves&&idx<found.Count;if(!b.Visible)continue;
   var s=found[idx];string when=s.Line2,play="";
   int sp=s.Line2.IndexOf(' ');if(sp>0){when=s.Line2.Substring(0,sp);string t=s.Line2.Substring(sp+1);int c=t.IndexOf(':');int h;if(c>0&&int.TryParse(t.Substring(0,c),out h))play=h+t.Substring(c);}
   string reg=SaveImport.RegionName(s.Region)+(s.Region!=ours?" → "+SaveImport.RegionName(ours):"");
   // ■ marcado  □ desmarcado  ✓ já no cartão  ✕ danificado
   b.Text=(!s.Ok?"✕  ":s.Present&&!s.Selected?"✓  ":s.Selected?"■  ":"□  ")+Lang.S("ÁREA")+" "+s.Area+"   "+when+"   "+play+"   "+reg+(!s.Ok?"   "+Err.Prefix(SaveImport.ProblemCode(s.Problem))+Lang.S("DANIFICADO"):"");
   b.Selected=s.Selected;b.Enabled=s.Ok;b.AccessibleName=b.Text;b.Invalidate();
  }
  savesPrev.Visible=savesNext.Visible=inSaves&&found.Count>6;savesPrev.Enabled=savesPage>0;savesNext.Enabled=(savesPage+1)*6<found.Count;
  savesCardInfo="";
  if(can)try{bool ex;var card=SaveImport.OurCard(OurCardPath(),out ex);if(card!=null)savesCardInfo=Lang.F("{0}  ·  {1} saves no cartão  ·  {2}/59 blocos livres",installation.region,SaveImport.OurSaves(card).Count,SaveImport.FreeBlocks(card));}catch{}
  saveStamp++;
 }
 void ToggleSave(int row){int idx=savesPage*6+row;if(idx<found.Count&&found[idx].Ok){found[idx].Selected=!found[idx].Selected;PlaySound();RefreshSection();}}
 void ScanDolphin(){
  PlaySound();var files=SaveImport.DolphinFiles();
  if(files.Count==0){found.Clear();savesNote=()=>Lang.S("Nenhum cartão do Dolphin foi encontrado. Use ESCOLHER ARQUIVO.");RefreshSection();return;}
  LoadSaves(files.ToArray(),false);
 }
 void PickSaveFiles(){
  using(var d=new OpenFileDialog{Multiselect=true,Title=Lang.S("Escolha o cartão ou os saves"),Filter=Lang.S("Saves do GameCube")+" (*.raw;*.gci;*.gcs;*.sav)|*.raw;*.gci;*.gcs;*.sav|"+Lang.S("Todos os arquivos")+" (*.*)|*.*"})
   if(d.ShowDialog(this)==DialogResult.OK)LoadSaves(d.FileNames,true);
 }
 // um arquivo escolhido ou arrastado: converte e grava na hora; a busca no Dolphin mostra a lista para escolher
 void LoadSaves(string[] files,bool now){
  if(preview||installation==null||askLang)return;
  if(preferences)ApplySidebar(false);
  if(section!=7){section=7;transition.Restart();}
  found=SaveImport.Collect(files);savesPage=0;MarkFitting();
  if(found.Count==0){savesNote=()=>Err.Prefix(301)+Lang.S("Nenhum save do Twin Snakes nesses arquivos.");RefreshSection();return;}
  if(now&&found.Any(s=>s.Selected)){ImportSelected();return;}
  int nf=found.Count;var why=found.Where(x=>!x.Ok).Select(x=>x.Problem).Distinct().ToList();
  savesNote=()=>Lang.F("{0} saves encontrados: marque os que quiser e clique em IMPORTAR.",nf)+string.Concat(why.Select(w=>" "+Err.Prefix(SaveImport.ProblemCode(w))+Lang.S(w)));
  RefreshSection();
 }
 void ImportSelected(){
  if(preview||installation==null)return;
  if(GameOpen()){savesNote=()=>Err.Prefix(306)+Lang.S("Feche o jogo antes de importar saves.");UiSound.Play(UiSound.Kind.Alert);RefreshSection();return;}
  var pick=found.Where(s=>s.Selected&&s.Ok).ToList();
  if(pick.Count==0){savesNote=()=>Lang.S("Nenhum save marcado.");RefreshSection();return;}
  try{
   var r=SaveImport.Import(profDir,OurRegion(),pick);
   string region=installation.region;
   savesNote=()=>{
    var parts=new List<string>();
    if(r.Added+r.Replaced>0)parts.Add(Lang.F("{0} saves convertidos para {1} e gravados no seu cartão.",r.Added+r.Replaced,region));
    if(r.Same>0)parts.Add(Lang.F("{0} já estavam no cartão.",r.Same));
    if(r.NoSpace>0)parts.Add(Err.Prefix(305)+Lang.F("{0} não couberam: o cartão tem 59 blocos, 3 por save, e sempre sobra lugar para 1 save novo.",r.NoSpace));
    if(r.Bad>0)parts.Add(Lang.F("{0} danificados ficaram de fora.",r.Bad));
    return string.Join(" ",parts);};
   UiSound.Play(r.Changed?UiSound.Kind.Choose:UiSound.Kind.Alert);
  }catch(Exception ex){savesNote=()=>Core.Friendly(ex);UiSound.Play(UiSound.Kind.Alert);}
  MarkFitting();RefreshSection();
 }
 void TW(Graphics g,string t,float x,float y,float w,float h,float size,Color c){
  if(string.IsNullOrEmpty(t))return;
  using(var f=new Font("Segoe UI",size,FontStyle.Regular,GraphicsUnit.Pixel))using(var br=new SolidBrush(c))g.DrawString(t,f,br,new RectangleF(x,y,w,h));
 }
 void T(Graphics g,string t,float x,float y,float size,Color c,FontStyle style=FontStyle.Regular,string face="Segoe UI"){
  using(var f=new Font(face,size,style,GraphicsUnit.Pixel))using(var br=new SolidBrush(c))g.DrawString(t,f,br,x,y,StringFormat.GenericTypographic);
 }
 void Line(Graphics g,float x,float y,float xx,float yy,Color c){using(var p=new Pen(c,1))g.DrawLine(p,x,y,xx,yy);}
 void Fill(Graphics g,RectangleF r,Color c){using(var b=new SolidBrush(c))g.FillRectangle(b,r);}
 void Panel(Graphics g,Rectangle r,Color c){Fill(g,r,c);using(var p=new Pen(Color.FromArgb(58,76,77)))g.DrawRectangle(p,r);}
 protected override void OnPaint(PaintEventArgs e){
  if(IsDisposed||Disposing||snapDone)return;
  try{PaintAll(e);}catch(ArgumentException){}catch(ObjectDisposedException){}catch(InvalidOperationException){}
 }
 void PaintAll(PaintEventArgs e){
  base.OnPaint(e);var g=e.Graphics;
  long t0=paintProf?Stopwatch.GetTimestamp():0;
  // every layer is kept at the window's own pixel size, so a picture is three plain copies (no scaling on
  // the window's thread): the backdrop gradient, the reel's frame (opaque) and the overlay (rebuilt only when it changes)
  EnsureBase();
  g.CompositingMode=CompositingMode.SourceCopy;g.InterpolationMode=InterpolationMode.NearestNeighbor;g.PixelOffsetMode=PixelOffsetMode.Half;
  g.DrawImageUnscaled(baseCache,0,0);
  var rr=ReelRect();
  if(reel!=null){
   if(reel.Size!=rr.Size)reel.Resize(rr.Size);
   reel.Draw(g,rr.Location);
  }
  g.CompositingMode=CompositingMode.SourceOver;
  if(reel==null){
   var st=g.Save();g.PixelOffsetMode=PixelOffsetMode.Default;g.InterpolationMode=InterpolationMode.Bilinear;g.TranslateTransform(ox,oy);g.ScaleTransform(k,k);
   if(motionFrame!=null){var target=new Rectangle(0,54,W,571);g.DrawImage(motionFrame,target);Fill(g,target,Color.FromArgb(108,7,16,19));}
   else DrawSnakeBackdrop(g);
   g.Restore(st);
  }
  int fade=(!reduceMotion&&transition.ElapsedMilliseconds<280)?(int)(135*Math.Pow(1-transition.ElapsedMilliseconds/280.0,2)):0;
  var cs=ClientSize;
  string key=String.Join("|",new[]{saveStamp.ToString(),section.ToString(),preferences.ToString(),locale.ToString(),art.ToString(),manual.ToString(),page.ToString(),artReady.ToString(),angle.ToString("F2",System.Globalization.CultureInfo.InvariantCulture),navY.ToString("F2",System.Globalization.CultureInfo.InvariantCulture),message,fade.ToString(),reduceMotion.ToString(),askLang.ToString(),ver,cs.Width.ToString(),cs.Height.ToString()});
  if(overlayCache==null||overlayKey!=key){
   if(overlayCache==null||overlayCache.Width!=cs.Width||overlayCache.Height!=cs.Height){if(overlayCache!=null)overlayCache.Dispose();overlayCache=new Bitmap(Math.Max(1,cs.Width),Math.Max(1,cs.Height),System.Drawing.Imaging.PixelFormat.Format32bppPArgb);}
   using(var layer=Graphics.FromImage(overlayCache)){
    layer.Clear(Color.Transparent);layer.SmoothingMode=SmoothingMode.AntiAlias;layer.InterpolationMode=InterpolationMode.HighQualityBicubic;layer.TextRenderingHint=TextRenderingHint.AntiAliasGridFit;
    layer.TranslateTransform(ox,oy);layer.ScaleTransform(k,k);DrawOverlay(layer,fade);
   }
   overlayKey=key;
  }
  g.DrawImageUnscaled(overlayCache,0,0);
  g.PixelOffsetMode=PixelOffsetMode.Default;g.TranslateTransform(ox,oy);g.ScaleTransform(k,k);
  g.SmoothingMode=SmoothingMode.AntiAlias;g.TextRenderingHint=TextRenderingHint.AntiAliasGridFit;Radio(g,781,8);
  if(askLang)DrawLangTitle(g);else DrawStatus(g);
  if(paintProf){double ms=(Stopwatch.GetTimestamp()-t0)*1000.0/Stopwatch.Frequency;profSum+=ms;profN++;if(ms>profMax)profMax=ms;
   if(profN>=120){try{File.AppendAllText(Path.Combine(Path.GetTempPath(),"mgstt-launcher-paint.txt"),String.Format(System.Globalization.CultureInfo.InvariantCulture,"{0:HH:mm:ss} paints {1} mean {2:F2} ms max {3:F2} ms client {4}x{5} reel {6}\r\n",DateTime.Now,profN,profSum/profN,profMax,cs.Width,cs.Height,reel!=null?reel.Version:-1));}catch{}profN=0;profSum=0;profMax=0;}}
 }
 static readonly bool paintProf=Environment.GetEnvironmentVariable("MGSTT_PAINT_PROF")=="1";double profSum,profMax;int profN;
 // tests: MGSTT_OFFSCREEN=1 opens the window off the screen without taking the focus (never over a game the
 // user plays); MGSTT_SNAPSHOT=<file prefix> saves two pictures 0.7 s apart after 4 s and closes
 static readonly bool offscreen=Environment.GetEnvironmentVariable("MGSTT_OFFSCREEN")=="1";
 protected override bool ShowWithoutActivation{get{return offscreen||base.ShowWithoutActivation;}}
 // tests: MGSTT_SAVES_TEST=<arquivo;arquivo> abre SAVES com eles (MGSTT_SAVES_NOW=1: importa na hora, como ao arrastar)
 protected override void OnShown(EventArgs e){base.OnShown(e);if(offscreen){Location=new Point(-6000,-6000);ShowInTaskbar=false;}
  string savesTest=Environment.GetEnvironmentVariable("MGSTT_SAVES_TEST");
  if(savesTest=="aba")BeginInvoke(new Action(()=>ChangeSection(7)));  // (só a aba, vazia)
  else if(!String.IsNullOrEmpty(savesTest))BeginInvoke(new Action(()=>LoadSaves(savesTest.Split(';'),Environment.GetEnvironmentVariable("MGSTT_SAVES_NOW")=="1")));
  string snap=Environment.GetEnvironmentVariable("MGSTT_SNAPSHOT");if(String.IsNullOrEmpty(snap))return;
  int n=0;var t=new System.Windows.Forms.Timer{Interval=4000};t.Tick+=(s,a)=>{t.Interval=700;try{using(var bm=new Bitmap(Width,Height)){DrawToBitmap(bm,new Rectangle(0,0,Width,Height));bm.Save(snap+"-"+n+".png");}}catch{}if(++n>=2){t.Stop();Close();}};t.Start();}
 // closing turns the window to dust (SnapClose.cs, our own: no Windows mod needed); MGSTT_SNAP=0: plain close
 bool snapDone=false,snapping=false;
 protected override void OnFormClosing(FormClosingEventArgs e){
  Trace("Closing reason="+e.CloseReason+" cancel="+e.Cancel+" snapDone="+snapDone+" snapping="+snapping);
  if(!snapDone&&(e.CloseReason==CloseReason.UserClosing||Environment.GetEnvironmentVariable("MGSTT_SNAP_FRAMES")!=null)&&SnapClose.Enabled){
   if(snapping){snapDone=true;base.OnFormClosing(e);return;}  // (a second X while the dust plays: close now)
   e.Cancel=true;snapping=true;
   try{motion.Stop();}catch{}
   if(reel!=null)reel.Paused=true;
   // (12/12) the dust runs after this close request has returned (never inside it: a Close() from inside the closing
   // was ignored and the window never closed); then the real close
   BeginInvoke(new Action(()=>SnapClose.Run(this,()=>{snapDone=true;try{Close();}catch{}})));return;
  }
  base.OnFormClosing(e);
 }
 protected override void OnFormClosed(FormClosedEventArgs e){Trace("Closed");if(reel!=null)reel.Dispose();base.OnFormClosed(e);}
 // the system status, every frame: what the launcher is doing now, with a pulse, a sweep along the top edge and the
 // new state sliding in over the old one (reduced motion: still). A click checks for an update now.
 Rectangle StatusRect(){return new Rectangle((int)(ox+27*k),(int)(oy+500*k),(int)(217*k),(int)(59*k));}
 string statusShown="",statusPrev="";Color statusColor,statusPrevColor;Stopwatch statusClock=Stopwatch.StartNew();
 void DrawStatus(Graphics g){
  string label;Color c;bool scan=false;
  if(updating){label=Lang.S("ATUALIZANDO");c=amber;scan=true;}
  else if(running){label=Lang.S("JOGO EM EXECUÇÃO");c=teal;}
  else if(pendingUpdate!=null){label=Lang.F("ATUALIZAÇÃO {0}",pendingUpdate.version);c=amber;}
  else if(checking&&checkClock.ElapsedMilliseconds>250){label=Lang.S("VERIFICANDO ATUALIZAÇÕES");c=teal;scan=true;}
  else if(preview){label=Lang.S("MODO PRÉVIA");c=amber;}
  else if(installation==null){label=Lang.S("NÃO INSTALADO");c=red;}
  else{label=Lang.S("PRONTO PARA JOGAR");c=teal;}
  if(label!=statusShown){statusPrev=statusShown;statusPrevColor=statusColor;statusShown=label;statusColor=c;statusClock.Restart();}
  bool still=reduceMotion;float t=(float)pulseClock.Elapsed.TotalSeconds;
  Panel(g,new Rectangle(27,500,217,59),Color.FromArgb(17,30,35));
  Fill(g,new RectangleF(27,500,217,2),Color.FromArgb(63,101,102));
  var clip=g.Clip;g.SetClip(new Rectangle(28,500,216,59));
  if(!still){float sx=27-70+((t*.42f)%1f)*(217+140);using(var b=new LinearGradientBrush(new RectangleF(sx,500,70,2),Color.FromArgb(0,c),Color.FromArgb(230,c),0f){WrapMode=WrapMode.TileFlipX})g.FillRectangle(b,sx,500,70,2);}
  T(g,Lang.S("STATUS DO SISTEMA"),39,508,10,muted,FontStyle.Regular,"Consolas");
  float cx=43.5f,cy=535.5f;
  if(!still){float p=(t%1.6f)/1.6f,r=3.5f+6.5f*p;using(var pn=new Pen(Color.FromArgb((int)(170*(1-p)*(1-p)),c),1.4f))g.DrawEllipse(pn,cx-r,cy-r,2*r,2*r);}
  float glow=still?1:.72f+.28f*(float)Math.Sin(t*3.1);
  using(var br=new SolidBrush(Color.FromArgb((int)(255*glow),c)))g.FillEllipse(br,cx-3.5f,cy-3.5f,7,7);
  float e=still?1:Math.Min(1,statusClock.ElapsedMilliseconds/340f),ease=1-(1-e)*(1-e)*(1-e);
  if(ease<1&&statusPrev.Length>0)StatusLabel(g,statusPrev,527-9*ease,(int)(255*(1-ease)));
  StatusLabel(g,label,527+9*(1-ease),(int)(255*ease));
  if(scan&&!still){
   // the scan: a light block running along a thin track
   Fill(g,new RectangleF(54,550,178,2),Color.FromArgb(40,c));
   float q=(t*.9f)%1f,bx=54+q*(178+40)-40;
   using(var b=new LinearGradientBrush(new RectangleF(bx,549,40,4),Color.FromArgb(0,c),Color.FromArgb(240,c),0f){WrapMode=WrapMode.TileFlipX})g.FillRectangle(b,Math.Max(54,bx),549,Math.Max(0,Math.Min(232,bx+40)-Math.Max(54,bx)),4);
  }else{
   string sub="v"+ver+(installation!=null?"  ·  "+installation.region:"");
   if(CanCheck())sub+="  ·  "+Lang.S("VERIFICAR")+" ›";
   T(g,sub,54,546,9,muted,FontStyle.Regular,"Consolas");
  }
  g.Clip=clip;
 }
 void StatusLabel(Graphics g,string s,float y,int alpha){
  if(alpha<=0)return;float size=14;
  using(var f=new Font("Segoe UI",size,FontStyle.Bold,GraphicsUnit.Pixel)){float w=g.MeasureString(s,f,PointF.Empty,StringFormat.GenericTypographic).Width;if(w>182)size=Math.Max(9,size*182/w);}
  T(g,s,54,y+(14-size)*.6f,size,Color.FromArgb(Math.Min(255,alpha),white),FontStyle.Bold);
 }
 // the picker's title: the same question in each language, one after the other
 void DrawLangTitle(Graphics g){
  float t=(float)pulseClock.Elapsed.TotalSeconds;
  if(reduceMotion){T(g,Lang.PickTitle[0]+"  /  "+Lang.PickTitle[1],338,168,22,white,FontStyle.Bold,"Bahnschrift");return;}
  int i=(int)(t/1.9f)%Lang.PickTitle.Length;float ph=t/1.9f-(float)Math.Floor(t/1.9f);
  float a=Math.Min(1,Math.Min(ph*5,(1-ph)*5));
  T(g,Lang.PickTitle[i],338,168+6*(1-a),27,Color.FromArgb((int)(255*a),white),FontStyle.Bold,"Bahnschrift");
  Fill(g,new RectangleF(338,204,140*a,2),Color.FromArgb((int)(200*a),teal));
 }
 void DrawOverlay(Graphics g,int fade){
  Fill(g,new RectangleF(0,0,W,54),Color.FromArgb(8,13,16));
  Line(g,0,54,W,54,Color.FromArgb(62,88,88));
  var mark=g.Save();g.TranslateTransform(24,5);g.ScaleTransform(1.3f,1.3f);Cube(g,0,0);g.Restore(mark);
  T(g,"RICKUBIK",77,11,24,white,FontStyle.Bold);T(g,"MGSTT 2.1 / PC EDITION",79,37,9,teal,FontStyle.Regular,"Consolas");
  using(var b=new LinearGradientBrush(new Rectangle(0,55,267,570),Color.FromArgb(185,17,32,38),Color.FromArgb(220,10,18,23),90))g.FillRectangle(b,0,55,267,570);
  Line(g,266,55,266,625,Color.FromArgb(60,83,86));
  Fill(g,new RectangleF(27,83,3,9),Color.FromArgb(88,214,196));
  T(g,"S H A D O W   M O S E S",38,80,11,muted,FontStyle.Regular,"Consolas");
  T(g,Lang.S(preferences?"AJUSTES":"CENTRAL"),26,102,31,white,FontStyle.Bold,"Bahnschrift");
  T(g,Lang.S(preferences?"DO LAUNCHER":"DE OPERA\u00c7\u00d5ES"),28,139,17,teal);
  Line(g,28,166,243,166,Color.FromArgb(51,76,80));
  if(!preferences)Line(g,29,373,244,373,Color.FromArgb(43,66,70));
  // Independent animated indicator, outside the buttons, follows selected row.
  for(int i=0;i<4;i++)Fill(g,new RectangleF(20+i,navY+5,1,33),Color.FromArgb(22+i*20,55,213,197));
  Fill(g,new RectangleF(24,navY+5,3,33),Color.FromArgb(145,235,220));
  // (the system status is drawn every frame, animated: DrawStatus)
  Line(g,28,575,243,575,Color.FromArgb(44,67,70));
  T(g,"MGSTT 2.1",29,585,12,white,FontStyle.Bold);
  T(g,"FAN PROJECT / BETA "+ver,29,603,9,muted,FontStyle.Regular,"Consolas");
  // Real existing cover artwork, private visual review. No fabricated art.
  Panel(g,new Rectangle(716,78,378,526),Color.FromArgb(95,14,23,28));
  DrawCase(g);
  Fill(g,new RectangleF(716,578,378,26),Color.FromArgb(135,8,13,17));
  T(g,manual?"MANUAL":"THE TWIN SNAKES",731,583,12,white,FontStyle.Bold);
  T(g,manual?(art==0?(page+1)+"/40":(page+1)+"/2"):artifactNames[art],987,584,10,teal,FontStyle.Regular,"Consolas");
  T(g,section==0?"TACTICAL ESPIONAGE ACTION":section==1?"SYSTEM / RENDER":section==2?"LOCAL / STORAGE":section==3?"LANGUAGE / EDITION":section==5?"SYSTEM / AUDIO":section==6?"SYSTEM / MOTION":section==7?"LOCAL / MEMORY CARD":"PROJECT / INFORMATION",292,91,12,teal,FontStyle.Regular,"Consolas");
  if(section==0){
   T(g,"METAL GEAR",290,124,47,white,FontStyle.Bold,"Bahnschrift");
   T(g,"SOLID",290,178,47,white,FontStyle.Bold,"Bahnschrift");
   T(g,"THE TWIN SNAKES",293,242,24,teal,FontStyle.Bold,"Bahnschrift");
   Fill(g,new RectangleF(293,284,48,3),red);Line(g,341,285,646,285,Color.FromArgb(54,75,76));
   T(g,Lang.S("EDI\u00c7\u00c3O"),292,309,12,muted,FontStyle.Regular,"Consolas");
   T(g,installation==null?"PAL / USA / JAP / KO":installation.region,292,332,23,white,FontStyle.Bold);
   T(g,Lang.S(installation==null?"Nenhuma instala\u00e7\u00e3o validada nesta pr\u00e9via.":"Discos e perfil vinculados \u00e0 instala\u00e7\u00e3o local."),292,369,13,muted);
   T(g,Lang.S("RENDERIZADOR"),292,414,12,teal,FontStyle.Regular,"Consolas");
   T(g,Lang.S(preview?"INICIALIZA\u00c7\u00c3O BLOQUEADA":"PRONTO PARA INICIAR"),292,533,15,teal,FontStyle.Bold);
   T(g,Lang.S(preview?"Dispon\u00edvel ap\u00f3s valida\u00e7\u00e3o da instala\u00e7\u00e3o.":"Use o bot\u00e3o Play ao lado da capa."),292,559,13,muted);
  }else if(section==1){
   T(g,Lang.S("GR\u00c1FICOS"),292,120,30,white,FontStyle.Bold);
   for(int i=0;i<10;i++)T(g,Lang.S(gfxLabels[i]),292+(i%2)*181,162+(i/2)*77,10,teal,FontStyle.Regular,"Consolas");
   T(g,Lang.S("Aplicados ao iniciar. O preset vale para o jogo inteiro, como no menu."),292,568,12,white);
   T(g,Lang.S("MSAA 2x: o dobro de pixels, sem MSAA. 8x: 4x MSAA + o dobro de pixels (beta)."),292,588,11,muted);
  }else if(section==2){
   T(g,Lang.S("ARQUIVOS"),292,136,33,white,FontStyle.Bold);
   T(g,Lang.S("01   Discos da edi\u00e7\u00e3o"),292,211,17,white);T(g,Lang.S("02   Perfil e saves isolados"),292,253,17,white);T(g,Lang.S("03   Recursos locais"),292,295,17,white);
   T(g,Lang.S(installation==null?"Dispon\u00edvel ap\u00f3s instala\u00e7\u00e3o validada.":"Pasta independente da instala\u00e7\u00e3o."),292,359,14,muted);
  }else if(section==3){
   T(g,translatedNav[locale][3],292,136,30,white,FontStyle.Bold);
   T(g,Lang.S("CAPA / MANUAL"),292,430,12,teal,FontStyle.Regular,"Consolas");
   T(g,artifactNames[art]+(editions[locale]<0?"  /  FALLBACK":""),292,455,18,white);
   T(g,Lang.S("O idioma vale para o launcher e para o jogo. A regi\u00e3o vem dos seus discos."),292,492,13,muted);
  }else if(section==7){
   T(g,translatedNav[locale][5],292,114,30,white,FontStyle.Bold);
   TW(g,Lang.S("Saves do GameCube de qualquer região: o launcher converte na hora para a sua edição."),292,152,410,38,12,muted);
   if(found.Count==0){
    TW(g,"1   "+Lang.S("PROCURAR NO DOLPHIN acha sozinho os cartões de memória do Dolphin."),292,256,410,40,13,white);
    TW(g,"2   "+Lang.S("ESCOLHER ARQUIVO, ou arraste para esta janela: cartão .raw ou saves .gci .gcs .sav (Dolphin, Nintendont)."),292,306,410,58,13,white);
    TW(g,"3   "+Lang.S("A conversão é na hora; o cartão anterior fica guardado em Profile\\saves\\backup."),292,374,410,40,13,white);
   }
   T(g,savesCardInfo,292,493,11,teal,FontStyle.Regular,"Consolas");
   TW(g,savesNote(),292,576,410,40,11,amber);
  }else if(section==5){
   T(g,Lang.S("SOM DO LAUNCHER"),292,136,30,white,FontStyle.Bold);
   T(g,Lang.S("Ativa os sons locais de navega\u00e7\u00e3o e sele\u00e7\u00e3o."),292,201,14,muted);
   T(g,Lang.S("O volume do jogo permanece independente."),292,230,14,muted);
  }else if(section==6){
   T(g,Lang.S("ANIMA\u00c7\u00d5ES"),292,136,30,white,FontStyle.Bold);
   T(g,Lang.S("Controle das transi\u00e7\u00f5es e efeitos da interface."),292,201,14,muted);
   T(g,Lang.S("Reduza o movimento para uma interface est\u00e1tica."),292,230,14,muted);
  }else{
   T(g,"MGSTT 2.1",292,136,35,white,FontStyle.Bold);
   T(g,Lang.S("Projeto de f\u00e3s, n\u00e3o oficial."),292,202,16,muted);
   T(g,"Metal Gear e The Twin Snakes",292,240,16,white);
   T(g,Lang.S("Marcas e artes de seus respectivos titulares."),292,270,13,muted);
   T(g,Lang.S("Atribui\u00e7\u00f5es e licen\u00e7as acompanham o pacote."),292,324,14,teal);
  }
  Fill(g,new RectangleF(0,625,W,55),Color.FromArgb(8,13,16));Line(g,0,625,W,625,Color.FromArgb(51,75,77));Fill(g,new RectangleF(28,650,6,6),preview?red:teal);
  string msg=Lang.S(message)??"";T(g,msg.Length>90?msg.Substring(0,87)+"...":msg,46,642,13,muted);
  T(g,"LOCAL / v"+ver,975,643,12,teal,FontStyle.Regular,"Consolas");
  if(askLang){
   // the first-start language picker (its title, animated, is drawn every frame: DrawLangTitle)
   Fill(g,new RectangleF(0,55,W,570),Color.FromArgb(214,6,11,14));
   Panel(g,new Rectangle(318,146,484,392),Color.FromArgb(246,12,21,25));
   Fill(g,new RectangleF(318,146,484,2),Color.FromArgb(63,101,102));Fill(g,new RectangleF(336,146,72,3),red);
   T(g,"LANGUAGE  \u00b7  IDIOMA  \u00b7  LANGUE  \u00b7  SPRACHE  \u00b7  \u8a00\u8a9e  \u00b7  \uc5b8\uc5b4",338,214,10,teal,FontStyle.Regular,"Consolas");
   T(g,"Vale para o launcher e para o jogo. D\u00e1 para trocar depois em Configura\u00e7\u00f5es.",338,486,11,muted);
   T(g,"Applies to the launcher and the game. You can change it later in Settings.",338,504,11,muted);
  }
  if(fade>0)Fill(g,new RectangleF(268,55,440,570),Color.FromArgb(fade,10,15,19));
 }
 protected override void Dispose(bool disposing){if(disposing){motion.Stop();motion.Dispose();hints.Dispose();if(overlayCache!=null)overlayCache.Dispose();if(motionFrame!=null)motionFrame.Dispose();foreach(var im in new[]{cover,back,spine,manualFront,manualBack,manualPage})if(im!=null)im.Dispose();if(clickSound!=null)clickSound.Dispose();if(backSound!=null)backSound.Dispose();if(snakeFrames!=null)foreach(var im in snakeFrames)if(im!=null)im.Dispose();}base.Dispose(disposing);}
}



