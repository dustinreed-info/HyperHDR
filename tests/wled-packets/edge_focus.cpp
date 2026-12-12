#include <base/ImageColorAveraging.h>
#include <cassert>
#include <chrono>
#include <fstream>
#include <iostream>

namespace {
	using Mapper = hyperhdr::ImageColorAveraging;
	using Layout = std::vector<LedString::Led>;
	using ImageRGB = Image<ColorRgb>;
	using Output = std::vector<linalg::aliases::float3>;
	constexpr int width = 640, height = 360;

	// A perimeter with overlapping rectangles, different pitches on each
	// side and a clipped rectangle at each endpoint.
	Layout perimeter()
	{
		Layout result;
		for (int edge=0; edge<4; ++edge)
		{
			const int count = std::array{53,32,49,31}[edge];
			for (int i=0; i<count; ++i)
			{
				const double center = ((edge<2 ? i : count-1-i) + .5) / count;
				const double radius = edge % 2 ? .0418 : .0235;
				const double low = std::max(0.,center-radius), high = std::min(1.,center+radius);
				if (edge % 2)
					result.push_back({edge==1?.9294:0.,edge==1?1.:.0706,low,high,false,0});
				else
					result.push_back({low,high,edge==0?0.:.8746,edge==0?.1254:1.,false,0});
			}
		}
		return result;
	}

	void paint(ImageRGB& image, int x, int y, int w, int h, uint8_t r, uint8_t g = 0, uint8_t b = 0)
	{
		for (int row=y; row<y+h; ++row)
			for (int col=x; col<x+w; ++col)
			{
				auto pixel = image.rawMem()+3*(row*image.width()+col);
				pixel[0]=r;
				pixel[1]=g;
				pixel[2]=b;
			}
	}

	void exercise(int top, int bottom, int left, int right, bool sparse)
	{
		ImageRGB picture(width,height);
		const auto layout=perimeter();
		Mapper original({},0,sparse,width,height,top,bottom,left,right,0,layout,true,.9f,.55f);
		Mapper focused({},Mapper::EdgeFocus,sparse,width,height,top,bottom,left,right,0,layout,true,.9f,.55f);
		assert(focused.samplingMap()["edgeFocus"].toBool() && !original.samplingMap().contains("edgeFocus"));
		for (const auto& entry : focused.samplingMap()["boxes"].toArray())
		{
			const auto box=entry.toArray();
			assert(box.size()==7 && box[4].toInt()>0 && box[6].toString().size()==16);
			assert(box[6].toString().contains('f'));
			assert(box[0].toInt()>=left && box[0].toInt()+box[2].toInt()<=width-right);
			assert(box[1].toInt()>=top && box[1].toInt()+box[3].toInt()<=height-bottom);
		}
		Output a,b;
		const int w=width-left-right, h=height-top-bottom;
		paint(picture,0,0,width,height,0);
		paint(picture,left,top,w,h,193,81,40);
		original.process(a,picture);
		focused.process(b,picture);
		assert(b.size()==165);
		for (size_t i=0; i<a.size(); ++i)
			assert(linalg::maxelem(linalg::abs(a[i]-b[i]))<1.e-6f);

		paint(picture,0,0,width,height,0);
		double share[2]{}, peak[2]{};
		int count=0;
		for (int zone=3; zone<50; ++zone)
		{
			const int x=left+int((zone+.5)*w/53);
			paint(picture,x-3,top,7,9,255);
			original.process(a,picture);
			focused.process(b,picture);
			int k=0;
			for (const Output* out : {&a,&b})
			{
				float sum=0;
				for (const auto& color : *out) sum+=color.x;
				assert(sum>0);
				share[k]+=(*out)[zone].x/sum;
				peak[k]+=(*out)[zone].x;
				++k;
			}
			++count;
			paint(picture,x-3,top,7,9,0);
		}
		assert(share[1]>share[0] && peak[1]>peak[0]);
		std::cout<<"Active "<<w<<"x"<<h<<" sparse "<<sparse<<" red target share "<<share[0]/count
			<<" -> "<<share[1]/count<<" target linear red "<<peak[0]/count<<" -> "<<peak[1]/count<<"\n";

		// No missed outermost line on any side, including odd crop offsets.
		for (int side=0; side<4; ++side)
		{
			const int x=left+(side==1?w-1:0), y=top+(side==2?h-1:0);
			paint(picture,x,y,side%2?1:w,side%2?h:1,255);
			focused.process(b,picture);
			constexpr int bounds[]={0,53,85,134,165};
			for (int i=bounds[side]; i<bounds[side+1]; ++i) assert(b[i].x>0);
			paint(picture,x,y,side%2?1:w,side%2?h:1,0);
		}
		// Subtitle-like white strokes within a dark lower zone.
		paint(picture,left+w/2-10,top+h-15,20,3,255,255,255);
		focused.process(b,picture);
		for (size_t i=85; i<134; ++i) assert(b[i].x==0);
	}

	// Sweep a small highlight one pixel per frame. Compare its known center
	// against the response centroid before spatial blur and temporal filtering.
	void motion(std::ostream* csv)
	{
		ImageRGB image(width,height);
		const auto layout=perimeter();
		Mapper original({},0,true,width,height,0,0,0,layout,true,.9f,.55f);
		Mapper focused({},Mapper::EdgeFocus,true,width,height,0,0,0,layout,true,.9f,.55f);
		paint(image,0,0,width,height,0);
		Output out;
		double error[2]{}, previous[2]{}, largest[2]{};
		int count=0;
		if (csv) *csv<<"center,mode,zone,linearRed\n";
		for (int x=64; x<width-64; ++x)
		{
			paint(image,x-3,0,7,9,255);
			int k=0;
			for (auto* mapper : {&original,&focused})
			{
				mapper->process(out,image);
				double sum=0,center=0;
				for (int i=0; i<53; ++i)
				{
					sum+=out[i].x;
					center+=(i+.5)*width/53*out[i].x;
					if (csv && out[i].x>0) *csv<<x<<','<<k<<','<<i<<','<<out[i].x<<'\n';
				}
				assert(sum>0);
				center/=sum;
				error[k]+=std::abs(center-(x+.5));
				if (count) largest[k]=std::max(largest[k],std::abs(center-previous[k]));
				previous[k]=center;
				++k;
			}
			paint(image,x-3,0,7,9,0);
			++count;
		}
		assert(error[1]<error[0] && largest[1]<largest[0]);
		std::cout<<"Motion MAE (pixels) "<<error[0]/count<<" -> "<<error[1]/count
			<<" max centroid step "<<largest[0]<<" -> "<<largest[1]<<"\n";
	}

	void replay(const char* path)
	{
		std::ifstream file(path,std::ios::binary);
		assert(file);
		ImageRGB image(width,height);
		const auto strips=perimeter();
		Mapper advanced({},0,true,width,height,0,0,0,strips,true,.9f,.55f);
		Mapper focus({},Mapper::EdgeFocus,true,width,height,0,0,0,strips,true,.9f,.55f);
		using Clock=std::chrono::steady_clock;
		Output result;
		double micros[2]{}, total[2]{}, maxima[2]{};
		int frames=0;
		while (file.read(reinterpret_cast<char*>(image.rawMem()),width*height*3))
		{
			int k=0;
			for (auto* mapper : {&advanced,&focus})
			{
				const auto start=Clock::now();
				mapper->process(result,image);
				micros[k]+=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
				float peak=0;
				for (const auto& value : result)
				{
					const float v=linalg::maxelem(value);
					assert(v<=1.000001f && linalg::minelem(value)>=0.f);
					total[k]+=v;
					peak=std::max(peak,v);
				}
				maxima[k]+=peak;
				++k;
			}
			++frames;
		}
		assert(frames==390 && file.gcount()==0);
		for (int k=0;k<2;++k)
			std::cout<<(k?"Focus":"Advanced")<<" frames "<<frames<<" us/frame "<<micros[k]/frames<<" mean LED max "
				<<total[k]/frames/strips.size()<<" mean frame peak "<<maxima[k]/frames<<"\n";
	}
}

void checkEdgeFocus(int argc, char** argv)
{
	for (bool sparse : {false,true})
	{
		exercise(0,0,0,0,sparse);
		exercise(0,0,79,81,sparse);
		exercise(43,49,0,0,sparse);
		exercise(7,17,61,25,sparse);
	}
	// A disabled box never acquires a sample. Interior and grouped LEDs
	// keep their old weights, even when a group spans opposite edges.
	const Layout other{{0,.2,0,.1,false,3},{.8,1,.9,1,false,3},{.3,.6,.3,.6,false,0},{0,.3,0,.2,true,0}};
	for (int size : {1,2,3,80})
	{
		ImageRGB img(size,size);
		for (int i=0; i<size; ++i) paint(img,i,0,1,size,i*3,90,0);
		Mapper original({},0,true,size,size,0,0,0,other,true,.9f,.55f);
		Mapper focused({},Mapper::EdgeFocus,true,size,size,0,0,0,other,true,.9f,.55f);
		Output a,b;
		original.process(a,img);
		focused.process(b,img);
		assert(a==b && b[0]==b[1] && b.back().x==0);
		const auto boxes=focused.samplingMap()["boxes"].toArray();
		assert(boxes[0].toArray().size()==6 && boxes[3].isNull());
	}
	int next=1;
	if (argc>2 && std::string(argv[1])=="--csv")
	{
		std::ofstream file(argv[2]);
		assert(file);
		motion(&file);
		next=3;
	}
	else motion(nullptr);
	for (int i=next; i<argc; ++i) replay(argv[i]);
}
