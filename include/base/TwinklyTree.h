#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <memory>

class TwinklyTree
{
public:
	static QJsonObject takeSettings(QJsonObject& device);
	static std::unique_ptr<TwinklyTree> create(const QJsonObject& settings);
	void configure(const QJsonObject& settings);
	~TwinklyTree();
	void submit(const unsigned char* rgb, unsigned width, unsigned height, const QJsonArray& crop);
	void clear();
	QJsonObject status() const;
	QJsonObject preview() const;

private:
	class Worker;
	explicit TwinklyTree(const QJsonObject& settings);
	std::unique_ptr<Worker> _worker;
};
