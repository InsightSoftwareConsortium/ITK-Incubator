# ==========================================================================
#
#   Copyright NumFOCUS
#
#   Licensed under the Apache License, Version 2.0 (the "License");
#   you may not use this file except in compliance with the License.
#   You may obtain a copy of the License at
#
#          https://www.apache.org/licenses/LICENSE-2.0.txt
#
#   Unless required by applicable law or agreed to in writing, software
#   distributed under the License is distributed on an "AS IS" BASIS,
#   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
#   See the License for the specific language governing permissions and
#   limitations under the License.
#
# ==========================================================================

import tempfile
import threading
from pathlib import Path

import itkConfig

# The test registers its factories itself, to place the one that is looked for last.
itkConfig.DefaultFactoryLoading = False

import itk

# Many factories give all threads time to find an incomplete list.
NUMBER_OF_FILLER_FACTORIES = 20000
NUMBER_OF_FIRST_USES = 10
NUMBER_OF_THREADS = 8


def test_first_factory_use_from_several_threads():
    for _ in range(NUMBER_OF_FILLER_FACTORIES):
        itk.ObjectFactoryBase.RegisterFactoryInternal(itk.OBJMeshIOFactory.New())
    itk.ObjectFactoryBase.RegisterFactoryInternal(itk.MetaImageIOFactory.New())

    image_type = itk.Image[itk.F, 2]
    image = image_type.New()
    image.SetRegions([4, 4])
    image.Allocate()
    image.FillBuffer(1.0)

    with tempfile.TemporaryDirectory() as directory:
        file_name = str(Path(directory) / "image.mha")
        itk.imwrite(image, file_name)

        for _ in range(NUMBER_OF_FIRST_USES):
            # ImageIOFactory serializes readers, so filters are needed to race with them.
            process_objects = [
                (
                    itk.ImageFileReader[image_type].New(FileName=file_name)
                    if index % 2
                    else itk.DiscreteGaussianImageFilter[image_type, image_type].New(
                        Input=image
                    )
                )
                for index in range(NUMBER_OF_THREADS)
            ]
            errors = []
            ready = threading.Barrier(NUMBER_OF_THREADS, timeout=30)

            def update(process_object):
                ready.wait()
                try:
                    process_object.Update()
                except RuntimeError as error:
                    errors.append(str(error))

            threads = [
                threading.Thread(target=update, args=(process_object,))
                for process_object in process_objects
            ]
            # Makes the next factory use the first one again.
            itk.ObjectFactoryBase.UnRegisterAllFactories()
            for thread in threads:
                thread.start()
            for thread in threads:
                thread.join()

            assert not errors, f"{len(errors)} threads failed: {errors[0]}"


if __name__ == "__main__":
    test_first_factory_use_from_several_threads()
