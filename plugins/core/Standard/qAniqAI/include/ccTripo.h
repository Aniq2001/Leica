#pragma once

//##########################################################################
//#  Leica Cloud Mapper AI - a 3D model from photos made by Tripo           #
//#  (openapi.tripo3d.com, the user's own key and credits)                  #
//##########################################################################

#include <QByteArray>
#include <QList>
#include <QString>

#include <functional>

namespace Tripo
{
	//! Asked a few times a second while Tripo works: true stops waiting (the Cancel button)
	using Cancelled = std::function<bool()>;
	//! Told what is happening ("Tripo is making the model: 40%")
	using Progress = std::function<void( const QString& )>;

	//! One photo of the building and the side it shows: "front", "back", "left" or "right"
	struct View
	{
		QString    side;
		QByteArray jpeg;
	};

	//! Tripo's models for 3D from photos, the newest first (its id for the API, and a name for the Settings list)
	struct Model
	{
		QString id, label;
	};
	QList<Model> Models();
	//! Its texture qualities: "standard" (30 credits a model on Tripo's price list) or "detailed" (40)
	QList<Model> TextureQualities();

	//! The credits left on the key; false with 'error' (the key refused, no connection)
	bool Balance( const QString& key, double& credits, QString& error );

	//! A textured 3D model of the building in 'views' (one photo: image to model; two or more with the front: multiview
	//! to model), made by Tripo and saved as a GLB at 'glbPath': each photo uploaded, the task started, waited for
	//! (up to 15 minutes, 'progress' told along the way), the model downloaded. 'taskId' for the report. False with
	//! 'error' in plain words. The test harness: LCM_TRIPO_FAKE_GLB names a GLB taken as Tripo's answer (nothing is sent)
	//! 'model' one of Models() (empty: Tripo's default), 'texture' one of TextureQualities() (empty: standard)
	bool MakeModel( const QString& key, const QString& model, const QString& texture, const QList<View>& views, const QString& glbPath,
	                const Cancelled& cancelled, const Progress& progress, QString& taskId, QString& error );
}
