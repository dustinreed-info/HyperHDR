// Standalone deterministic renderer. It never creates an output worker or opens a socket.
#include "../../sources/base/TwinklyTree.cpp"
#include <iostream>

int main()
{
	QJsonArray coords;
	for (int i=0;i<540;++i) {
		const double y=1-std::sqrt((i+.5)/540.);
		const double a=i*2.39996323;
		coords.append(QJsonObject{{"x",(1-y)*std::sin(a)},{"y",y},{"z",(1-y)*std::cos(a)}});
	}
	std::array<Painter,3> renderers{};
	const QStringList names{"Cinematic","Spatial","Festive"};
	for(int i=0;i<3;++i) {
		auto& r=renderers[i];
		r.points=positions({{"source","3d"},{"coordinates",coords}},540,0);
		r.style=names[i];
		r.count=540;
		r.level=.20f;
		r.reset();
	}
	QByteArray frames;
	for (int f=0;f<168;++f) {
		Grid grid{};
		const double a=6.2831853*f/168;
		for (int j=0;j<Height;++j) for (int i=0;i<Width;++i) {
			const double u=double(i)/(Width-1),v=double(j)/(Height-1);
			const double dx=u-.5-.46*std::sin(a),dy=v-.5-.36*std::cos(2*a);
			const float spot=std::exp(-16*(dx*dx+dy*dy));
			const float glow=.5+.5*std::cos(3.5*u+2*v+a);
			const auto sky=mix({16,16,84},{4,146,217},glow);
			const auto land=mix({99,6,87},{215,18,68},1-glow);
			const auto base=mix(sky,land,float(.5+.5*std::tanh((v-.55-.09*std::sin(4*u+a))*6)));
			auto& px=grid.points[j*Width+i];
			px=mix(base,{255,170,28},spot);
			for(float c:px) frames.append(char(c+.5f));
		}
		for(auto& painter:renderers) {
			painter.render(grid,14);
			frames.append(painter.bytes);
		}
	}
	std::cout << frames.toBase64().constData();
}
