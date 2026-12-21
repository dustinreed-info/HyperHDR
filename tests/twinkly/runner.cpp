// Pipe 96 x 54 RGB24 frames into the same class used in HyperHdrInstance.
#include <base/TwinklyTree.h>
#include <QCoreApplication>
#include <QJsonDocument>
#include <QThread>
#include <iostream>
#include <array>
#include <chrono>

int main(int argc, char** argv)
{
	QCoreApplication app(argc,argv);
	if (argc!=6 && argc!=7) return 2;
	QJsonObject config{{"type","wled"},{"twinklyEnabled",true},
		{"twinklyHost",QString::fromLatin1(argv[1])},{"twinklyMac",QString::fromLatin1(argv[2])},
		{"twinklyStyle",QString::fromLatin1(argv[3])},{"twinklyBrightness",QString::fromLatin1(argv[4]).toInt()},
		{"twinklyFps",QString::fromLatin1(argv[5]).toInt()}};
	if (argc==7) {
		const auto flags=QString::fromLatin1(argv[6]).split(',');
		config.insert("twinklyMirrorX",flags.contains("mirror"));
		config.insert("twinklyOffOnIdle",flags.contains("off"));
	}
	auto output=TwinklyTree::create(config);
	if (!output) return 3;
	auto log=[&] {
		std::cout << QJsonDocument(output->status()).toJson(QJsonDocument::Compact).constData() << std::endl;
	};
	std::array<unsigned char,96*54*3> image;
	auto next=std::chrono::steady_clock::now();
	while (std::cin.read(reinterpret_cast<char*>(image.data()),image.size())) {
		output->submit(image.data(),96,54,{});
		if (std::chrono::steady_clock::now()>=next) {
			log();
			next=std::chrono::steady_clock::now()+std::chrono::milliseconds(180);
		}
		QCoreApplication::processEvents();
	}
	output->clear();
	for (int i=0;i<30;++i) {
		QThread::msleep(40);
		const auto state=output->status().value("state").toString();
		if (state!="Streaming" && state!="Connecting to tree") break;
	}
	log();
	return 0;
}
