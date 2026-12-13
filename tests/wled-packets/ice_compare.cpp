#include <led-drivers/Upstream.h>
#include <led-drivers/R9.h>
#include <led-drivers/IceStudio.h>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <cassert>
#include <cmath>
#include <chrono>
#include <fstream>
#include <random>
#include <thread>

using namespace linalg::aliases;
using Order = LedString::ColorOrder;
using Input = std::vector<float3>;
using Frame = IcePair::Frame;
constexpr auto rgb = Order::ORDER_RGB;

static void ranges()
{
	constexpr Order orders[] = {rgb, Order::ORDER_RBG, Order::ORDER_BGR, Order::ORDER_GRB, Order::ORDER_BRG, Order::ORDER_GBR};
	unsigned frames = 0;
	float peak = 0;
	std::mt19937 random(24);
	// Every threshold and intensity step, all zero masks, measured style
	// coefficient triples, and fractional values between UI steps.
	for (int m = 0; m <= 20; ++m)
	for (int i = 10; i <= 100; ++i)
	for (int mask = 0; mask < 12; ++mask)
	{
		float3 point{float(mask & 1), float((mask >> 1)&1), float((mask >> 2)&1)};
		if (mask == 8) point = {.85f,.92f,1.f};
		if (mask == 9) point = {1.f,.85f,.55f};
		if (mask == 10) point = {.01f,.5f,.99f};
		if (mask == 11) point = {float(random()%1001)/1000,float(random()%1001)/1000,float(random()%1001)/1000};
		IceSelection s;
		s.standard = s.enhanced = {m/20.f,i/20.f,point};
		IcePair pair;
		Upstream reference;
		std::vector<uint8_t> expected;
		auto order = orders[(m+i+mask)%6];
		const int period = (i%3 == 0) ? 8 : (i%3 == 1) ? 16 : 33;
		for (int t=0;t<14;++t)
		{
			const float level = t < 3 ? .5f : t < 12 ? (t+120.25f)/255.f : 0.f;
			Input colors{float3{0.f},float3{1.f},float3{level},float3{1.f/255},float3{level,.71f,.18f},float3{.25f/255},float3{1,0,0}};
			reference.renderRgbwFrame(colors,period,s.standard.threshold,s.standard.intensity,point,expected,0,order);
			pair.render(colors,s,period,order,true);
			assert(expected.size()==pair.standard().size());
			for (const auto& state : reference.states)
			{
				float value = linalg::maxelem(linalg::abs(state.error));
				assert(std::isfinite(value));
				peak = std::max(peak,value);
				assert(value <= std::max(.5f, .5f*s.standard.intensity)+1.e-4f);
			}
			for (size_t n=0;n<expected.size();++n) assert(expected[n]*257==pair.standard()[n]);
			if (mask < 7) for (size_t n=3;n<expected.size();n+=4) assert(expected[n]==0);
			if (!mask) for (size_t n=3;n<expected.size();n+=4) assert(pair.enhanced()[n]==0);
			if (m==20 && mask==7) assert(pair.enhanced()[7] && expected[7]);
			++frames;
		}
	}
	std::cout << "Peak absolute RGB carry " << peak << "\n";
	std::cout << frames << " matched Standard frames across 21 thresholds, 91 intensities and 12 white points per setting\n";
}

static void profiles()
{
	QTemporaryDir dir;
	assert(dir.isValid());
	const auto file = dir.filePath("bank.json");
	QJsonObject device{{"ice_white_mixer_threshold",.2},{"stabilizeNearBlack",true}};
	IceStudio studio(device,file);
	auto read = [&](){return studio.command({},false);};
	const auto original = read()["bank"].toObject();
	auto bank = original;
	bank["engine"] = "standard";
	auto command = [&](QString action, QJsonObject payload, bool readOnly=false) {
		return studio.command({{"action",action},{"bank",QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact))},
			{"revision",read()["revision"]}},readOnly);
	};
	for (int i=0;i<5;++i)
	{
		studio.setSource(i,false);
		assert(read()["profile"].toString()==QStringList({"base","sdr","hdr10","dolby","hlg"})[i]);
		studio.setSource(i,true);
		assert(read()["profile"]=="game");
	}
	studio.setSource(255,false);
	assert(read()["profile"]=="base");
	auto adaptive = original;
	auto groups = adaptive["profiles"].toObject();
	auto base = groups["base"].toObject();
	auto tuned = base["enhanced"].toObject();
	auto update = [&](QJsonValue value) {
		tuned["adaptive"] = value;
		base["enhanced"] = tuned;
		groups["base"] = base;
		adaptive["profiles"] = groups;
	};
	update(1);
	assert(command("try", adaptive).isEmpty());
	update(true);
	assert(command("try", adaptive)["bank"] == adaptive);
	assert(command("restore", {})["bank"] == original);
	auto bad = bank;
	bad["profiles"]=QJsonObject{};
	assert(command("try",bad).isEmpty());
	assert(command("save",bank,true).isEmpty());
	assert(command("try",bank)["engine"]=="standard");
	assert(command("restore",{})["bank"]==original);
	assert(command("save",bank)["bank"]==bank);
	IceStudio restarted(device,file);
	assert(restarted.command({},false)["bank"]==bank);
	assert(command("undo",{})["bank"]==original);
	studio.command({{"action","compare"}},false);
	studio.render({float3{.9f,.6f,.7f}},8,Order::ORDER_BGR);
	assert(studio.command({{"action","compare"}},false)["sample"].toObject().isEmpty());
	studio.submitted();
	auto sample=studio.command({{"action","compare"}},false)["sample"].toObject();
	assert(sample["serial"].toInt()==1 && sample["enhanced"].toArray().size()==4 && sample["standard"].toArray().size()==4);
	assert(sample["enhanced"].toArray()[0].toInt() > sample["enhanced"].toArray()[2].toInt());
	for (int i=0; i<9; ++i)
	{
		studio.render({float3{float(i%2)/255}},8,Order::ORDER_BGR);
		studio.submitted();
	}
	std::this_thread::sleep_for(std::chrono::milliseconds(65));
	studio.render({float3{1.f/255}},8,Order::ORDER_BGR);
	studio.submitted();
	sample=studio.command({{"action","compare"}},false)["sample"].toObject();
	assert(sample["transitions"].toInt()==10);
	const auto totals=sample["totals"].toArray();
	assert(totals.at(1).toArray().first().toInt()==9 && totals.at(3).toArray().first().toInt()==9);
	std::cout << "Source selection, malformed profiles, read-only, trial, restore, restart, undo and paired sampling passed\n";
}

static void adaptiveRgbw()
{
	IceSelection base, adaptive;
	adaptive.enhanced.adaptive = true;
	IcePair before, after, alone;
	unsigned darkA = 0, darkB = 0, whiteA = 0, whiteB = 0;
	Frame prevA, prevB;
	for (int i = 0; i < 200; ++i)
	{
		const float delta = (i % 2 ? .1f : -.1f) / 255.f;
		const Input in{float3{.5f/255.f + delta}, float3{.72f + delta}};
		const auto& a = before.render(in, base, 8, rgb, true);
		const auto& b = after.render(in, adaptive, 8, rgb, true);
		assert(alone.render(in, adaptive, 8, rgb, false) == b);
		assert(before.standard() == after.standard());
		if (i > 0)
		{
			darkA += std::abs(int(a[0]) - prevA[0]);
			darkB += std::abs(int(b[0]) - prevB[0]);
			whiteA += std::abs(int(a[7]) - prevA[7]);
			whiteB += std::abs(int(b[7]) - prevB[7]);
		}
		assert(b[0] && b[0] < 257);
		assert(std::abs(in[1].x * 65535.f - b[4] - 1.8f*b[7]) <= .51f);
		prevA = a;
		prevB = b;
	}
	assert(darkB * 3 < darkA && whiteB * 3 < whiteA);
	const Input cut{float3{.99f,.66f,.55f},float3{1.f}};
	IcePair cold;
	const auto& a = before.render(cut, base, 8, rgb, true);
	const auto& b = after.render(cut, adaptive, 8, rgb, true);
	assert(b == cold.render(cut, adaptive, 8, rgb, true));
	assert(b[3] < a[3] && b[0] > a[0] && b[7] == a[7]);
	for (int c = 0; c < 3; ++c)
		assert(std::abs(cut[0][c] * 65535.f - b[c] - 1.8f*b[3]) <= .51f);
	const Input off(2, float3{0.f});
	assert(after.render(off, adaptive, 8, rgb, false) == Frame(8, 0));
	// An initially sub-code white target must converge instead of sticking at zero.
	for (int i = 0; i < 80; ++i)
	{
		const Input steady(2, float3{1.75f/255.f});
		if (i == 79) assert(after.render(steady, adaptive, 8, rgb, false) == before.render(steady, base, 8, rgb, false));
		else after.render(steady, adaptive, 8, rgb, false);
	}
	std::cout << "Adaptive 200 ticks, summed 16-bit changes in dark RGB " << darkA << " to " << darkB
		<< ", white " << whiteA << " to " << whiteB << ", cuts and neutral highlights passed\n";
}

static void shadows()
{
	IcePair pair;
	IceSelection s;
	s.enhanced = {.2f,1.8f,float3{1.f},0,2};
	int changes=0, last=0, baseline=0, ref=0;
	for (int i=0;i<120;++i)
	{
		const int code = i%2 ? 145 : 112;
		int current = pair.render({float3{code/65535.f}},s,8,rgb,false)[0];
		changes += current != last;
		baseline += (code>128) != ref;
		ref = code>128;
		last = current;
	}
	assert(changes==0 && baseline==119);
	for (int c : {160,145,110,90,0,300}) {
		const auto y = pair.render({float3{c/65535.f}},s,8,rgb,false)[0];
		assert(y == (c>=257 ? c : c>=110 ? 257 : 0));
	}
	std::cout << "First-step oscillations " << baseline << " -> " << changes << " on a synthetic 112/145 ramp, prompt step release\n";
}

// Reconstruct only the ideal electrical model. This cannot establish optical accuracy.
static void measure(std::istream* orbit)
{
	IcePair pair, guarded, rich;
	IceSelection s;
	s.standard=s.enhanced={.2f,1.8f,float3{1.f}};
	s.enhanced.shadows=1;
	auto opt=s;
	opt.enhanced.reserve=.5f;
	opt.enhanced.shadows=2;
	auto reserve=s;
	reserve.enhanced.reserve=1;
	R9 previous;
	Frame old;
	constexpr int modes=4;
	double errors[modes]{}, white[modes]{}, variation[modes]{}, maxStep[modes]{};
	int active[modes]{}, reversals[modes]{}, repeats[modes]{};
	int count=0, frames=0;
	Frame last[modes];
	Input input(165);
	while (true) {
		if (orbit) {
			if (!orbit->read(reinterpret_cast<char*>(input.data()),input.size()*sizeof(float3))) break;
		} else {
			if (frames==1024) break;
			for (size_t j=0;j<input.size();++j) {
				float level = frames/1023.f;
				input[j] = j%2 ? float3{level,.6f*level,.4f*level} : float3{level};
			}
		}
		previous.renderRgbwFrame16(input,.2f,1.8f,float3{1.f},old,rgb);
		previous.stabilizeNearBlack(old);
		assert(pair.render(input,s,8,rgb,true)==old);
		guarded.render(input,opt,8,rgb,false);
		rich.render(input,reserve,8,rgb,false);
		const Frame* outputs[]={&pair.standard(),&old,&guarded.enhanced(),&rich.enhanced()};
		static_assert(std::size(outputs)==modes);
		for (int k=0;k<modes;k++) {
			const auto& out=*outputs[k];
			for (size_t i=0;i<input.size();i++) {
				const size_t off=i*4;
				for (int j=0;j<3;j++)
					errors[k]+=std::abs((out[off+j]+out[off+3]*1.8)/257.-input[i][j]*255.);
				white[k]+=out[off+3]/257.;
				active[k]+=out[off+3]!=0;
				if (!orbit && frames && i==0) {
					// Integer tenths avoid spurious reversals at equal reconstructed drive.
					const int step=10*(out[0]-last[k][0])+18*(out[3]-last[k][3]);
					reversals[k]+=step<0;
					repeats[k]+=step==0;
					maxStep[k]=std::max(maxStep[k],std::abs(step)/2570.);
				}
				if (frames) variation[k]+=std::abs(int(out[off+3])-int(last[k][off+3]))/257.;
			}
			last[k]=out;
		}
		count += int(input.size());
		++frames;
	}
	assert(frames>1);
	std::cout << frames << " frames of 165 LEDs, R9 == R10 default. Mean reconstruction error, W drive, absolute W step, W active (%)\n";
	for (int i=0;i<modes;++i) {
		std::cout << i << " " << errors[i]/(3*count) << " " << white[i]/count << " " << variation[i]/(count-165)
			<< " " << active[i]*100./count;
		if (!orbit) std::cout << " neutral ramp reversals " << reversals[i] << " holds " << repeats[i] << " max step " << maxStep[i];
		std::cout << "\n";
	}
	assert(white[3]<=white[1]);
}

// Quantify upstream's deliberate 8-bit tradeoffs and receiver-independent
// models under identical optical assumptions. An intensity below unity can
// saturate the dedicated die before it reaches the requested transfer.
static void limits()
{
	IcePair pair;
	IceSelection s;
	s.standard = s.enhanced = {1.f,1.8f,float3{1.f}};
	const Input level{float3{1.f/255.f},float3{1.f},float3{.5f},float3{.9f,.4f,.3f}};
	pair.render(level,s,8,rgb,true);
	assert(pair.standard()[3] == 257 && pair.standard()[0] == 0);
	s.standard.intensity = s.enhanced.intensity = .5f;
	pair.render(level,s,8,rgb,true);
	assert(pair.standard()[4] == 0 && pair.standard()[7] == 65535);
	assert(pair.enhanced()[4] >= 32767 && pair.enhanced()[7] == 65535);
	s.standard = s.enhanced = {.2f,1.8f,float3{1.f}};
	pair.render(level,s,8,rgb,true);
	const auto full = pair.enhanced();
	const auto standard = pair.standard();
	assert(standard[3]==0 && full[3]==0);
	s.enhanced.reserve = 1.f;
	pair.render(level,s,8,rgb,true);
	assert(pair.enhanced()[15] < full[15] && pair.enhanced()[11]==full[11]);
	for (int channel=0;channel<3;++channel) {
		int last=65536;
		for (int k=100;k>=0;--k) {
			s.standard.white=float3{1.f};
			s.standard.white[channel]=float(k)/100.f;
			pair.render(level,s,8,rgb,true);
			assert(pair.standard()[7] <= last);
			last = pair.standard()[7];
		}
		assert(last==0);
	}
	std::cout << "Compatibility limits, saturated W at intensity 0.5, RGB reserve and coefficient sweeps passed\n";
}

static void throughput()
{
	Input in(165);
	constexpr int frames = 8000;
	for (int mode=0;mode<5;++mode)
	{
		Upstream original;
		R9 old;
		IcePair pair;
		IceSelection s;
		s.standard = s.enhanced = {.2f,1.8f,float3{1.f},0,1};
		s.useStandard = mode==2;
		Frame f;
		std::vector<uint8_t> bytes;
		unsigned long long sum=0;
		auto begin = std::chrono::steady_clock::now();
		for (int n=0;n<frames;++n)
		{
			for (unsigned i=0;i<in.size();++i) in[i]=float3{float((n+i)%1024)/1023.f};
			if (mode==0) {
				original.renderRgbwFrame(in,8,.2f,1.8f,float3{1.f},bytes,0,rgb);
				sum+=bytes[3]*257;
			} else if (mode==1) {
				old.renderRgbwFrame16(in,.2f,1.8f,float3{1.f},f,rgb);
				old.stabilizeNearBlack(f);
				sum+=f[3];
			} else sum+=pair.render(in,s,8,rgb,mode==4)[3];
		}
		double us = std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-begin).count()/frames;
		std::cout << "Host microseconds per 165 LED frame " << mode << " " << us << " checksum " << sum << "\n";
	}
}

int main(int argc,char** argv)
{
	limits();
	throughput();
	ranges();
	profiles();
	adaptiveRgbw();
	shadows();
	measure(nullptr);
	for (int i=1;i<argc;++i) {
		std::ifstream file(argv[i],std::ios::binary);
		assert(file);
		measure(&file);
	}
}
